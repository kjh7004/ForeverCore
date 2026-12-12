/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

// Golden monsters: a small share of the hostile creatures that come into the world are golden: bigger, with more
// health, announced to the players nearby. Killing one pays bonus gold and refine stones. Settings: Golden.*
// (worldserver.conf.d/zz-golden.conf, ".reload config").
// Elite monsters: another share become elites: much bigger (3x by default), more health, harder hits, more experience
// and a reward. A creature is golden or elite, never both. Settings: Elite.* (worldserver.conf.d/zz-elite.conf).
// The client keeps one name per creature entry, so an elite is told apart by its size and the "엘리트 <name>" notices.

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Group.h"
#include "Map.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include <cstdio>
#include <limits>
#include <vector>
#include <mutex>
#include <string>
#include <unordered_map>

namespace Golden
{
    constexpr uint32 ITEM_STONE_LOW  = 9100001;   // refine stones (custom_refine.cpp)
    constexpr uint32 ITEM_STONE_MID  = 9100002;
    constexpr uint32 ITEM_STONE_HIGH = 9100003;

    enum class Kind : uint8 { Golden, Elite };
    struct Info { float Scale; Kind Type; };
    std::mutex Lock;
    std::unordered_map<ObjectGuid, Info> Monsters;   // golden creatures now in the world

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }

    bool IsKind(Unit const* unit, Kind kind)
    {
        if (!unit || !unit->IsCreature())
            return false;
        std::lock_guard lk(Lock);
        auto itr = Monsters.find(unit->GetGUID());
        return itr != Monsters.end() && itr->second.Type == kind;
    }

    std::string Money(uint64 copper)
    {
        std::string text;
        if (copper >= 10000)
            text += std::to_string(copper / 10000) + "골드 ";
        text += std::to_string((copper / 100) % 100) + "실버";
        return text;
    }

    bool CanBeGolden(Creature const* c)
    {
        if (c->IsPet() || c->IsSummon() || c->IsGuardian() || c->IsTotem() || c->IsCritter() || c->IsCivilian())
            return false;
        if (c->IsDungeonBoss() || c->isWorldBoss() || c->GetNpcFlags() != 0 || c->GetCreatureType() == CREATURE_TYPE_CRITTER)
            return false;
        if (c->GetLevel() < 5 || c->IsTrigger() || !c->GetMap())
            return false;
        return true;
    }

    void Announce(Creature* creature, std::string const& text, float range)
    {
        Map::PlayerList const& players = creature->GetMap()->GetPlayers();
        for (Map::PlayerList::const_iterator itr = players.begin(); itr != players.end(); ++itr)
        {
            Player* player = itr->GetSource();
            if (player && !player->GetSession()->IsBot() && player->IsWithinDistInMap(creature, range))
            {
                player->GetSession()->SendNotification("%s", text.c_str());
                ChatHandler(player->GetSession()).SendSysMessage("|cffffd100" + text + "|r");
            }
        }
    }
}

class creature_golden_spawn : public AllCreatureScript
{
public:
    creature_golden_spawn() : AllCreatureScript("creature_golden_spawn") { }

    static void Make(Creature* creature, Golden::Kind kind, float scale, uint32 healthPct)
    {
        using namespace Golden;
        creature->SetObjectScale(creature->GetObjectScale() * scale);
        uint64 health = creature->GetMaxHealth() * healthPct / 100;
        creature->SetMaxHealth(health);
        creature->SetFullHealth();
        std::lock_guard lk(Lock);
        Monsters[creature->GetGUID()] = { scale, kind };
    }

    void OnCreatureAddWorld(Creature* creature) override
    {
        using namespace Golden;
        if (!CanBeGolden(creature) || !creature->IsHostileToPlayers())
            return;
        bool const dungeon = creature->GetMap()->IsDungeon();

        if (sConfigMgr->GetBoolDefault("Golden.Enable", true, true)
            && (!dungeon || sConfigMgr->GetBoolDefault("Golden.InDungeons", false, true))
            && urand(1, 10000) <= Cfg("Golden.ChancePer10000", 50))   // 50 = 0.5%
        {
            Make(creature, Kind::Golden, float(Cfg("Golden.ScalePct", 160)) / 100.0f, Cfg("Golden.HealthPct", 300));
            Announce(creature, "황금 " + creature->GetName() + "이(가) 근처에 나타났습니다!", float(Cfg("Golden.AnnounceRange", 120)));
            return;
        }

        if (sConfigMgr->GetBoolDefault("Elite.Enable", true, true)
            && (!dungeon || sConfigMgr->GetBoolDefault("Elite.InDungeons", false, true))
            && urand(1, 10000) <= Cfg("Elite.ChancePer10000", 100))   // 100 = 1%
        {
            Make(creature, Kind::Elite, float(Cfg("Elite.ScalePct", 300)) / 100.0f, Cfg("Elite.HealthPct", 400));
            if (sConfigMgr->GetBoolDefault("Elite.Announce", true, true))
                Announce(creature, "엘리트 " + creature->GetName() + "이(가) 근처에 나타났습니다!", float(Cfg("Elite.AnnounceRange", 120)));
        }
    }

    void OnCreatureRemoveWorld(Creature* creature) override
    {
        std::lock_guard lk(Golden::Lock);
        Golden::Monsters.erase(creature->GetGUID());
    }
};


namespace GoldenDrops
{
    // Golden monsters drop world-drop gear: bind-on-equip weapons and armor that some creature or reference loot table can drop,
    // near the monster's level. Gathered once at startup.
    struct Candidate { uint32 Entry; uint32 Level; uint32 Quality; };
    std::vector<Candidate> Pool;

    void Load()
    {
        Pool.clear();
        std::unordered_map<uint32, bool> droppable;
        for (char const* table : { "creature_loot_template", "reference_loot_template" })
            if (QueryResult result = WorldDatabase.PQuery("SELECT DISTINCT Item FROM {} WHERE ItemType = 0", table))
                do droppable[result->Fetch()[0].GetUInt32()] = true; while (result->NextRow());

        for (auto const& [entry, proto] : sObjectMgr->GetItemTemplateStore())
        {
            if (!droppable.contains(entry))
                continue;
            if (proto.GetClass() != ITEM_CLASS_WEAPON && proto.GetClass() != ITEM_CLASS_ARMOR)
                continue;
            if (proto.GetQuality() < ITEM_QUALITY_UNCOMMON || proto.GetQuality() > ITEM_QUALITY_EPIC || proto.GetBonding() != BIND_ON_EQUIP)
                continue;
            InventoryType inv = proto.GetInventoryType();
            if (inv == INVTYPE_NON_EQUIP || inv == INVTYPE_BODY || inv == INVTYPE_TABARD || inv == INVTYPE_AMMO || inv == INVTYPE_BAG)
                continue;
            int32 req = proto.GetBaseRequiredLevel();
            uint32 level = req > 0 ? uint32(req) : uint32(std::max<int32>(1, int32(proto.GetBaseItemLevel()) - 5));
            Pool.push_back({ entry, level, proto.GetQuality() });
        }
        TC_LOG_INFO("server.loading", ">> Golden monsters: {} world-drop items", Pool.size());
    }

    // A random world-drop item for a monster of 'level' (0 = none near that level).
    uint32 Pick(uint32 level)
    {
        std::vector<uint32> weights;
        {
            std::string text = sConfigMgr->GetStringDefault("Golden.ItemQualityWeights", "70 25 5", true);
            uint32 n = 0; bool any = false;
            for (char c : text + " ")
            {
                if (c >= '0' && c <= '9') { n = n * 10 + uint32(c - '0'); any = true; }
                else if (any) { weights.push_back(n); n = 0; any = false; }
            }
            weights.resize(3, 0);
        }
        uint32 total = weights[0] + weights[1] + weights[2];
        uint32 quality = ITEM_QUALITY_UNCOMMON;
        if (total)
        {
            uint32 roll = urand(1, total);
            quality = roll <= weights[0] ? ITEM_QUALITY_UNCOMMON : (roll <= weights[0] + weights[1] ? ITEM_QUALITY_RARE : ITEM_QUALITY_EPIC);
        }
        uint32 lo = level > 6 ? level - 6 : 1, hi = level + 1;
        std::vector<uint32> exact, near;
        for (Candidate const& c : Pool)
            if (c.Level >= lo && c.Level <= hi)
            {
                near.push_back(c.Entry);
                if (c.Quality == quality)
                    exact.push_back(c.Entry);
            }
        if (!exact.empty())
            return exact[urand(0, uint32(exact.size()) - 1)];
        if (!near.empty())
            return near[urand(0, uint32(near.size()) - 1)];
        return 0;
    }

    // Puts the item in the player's bags as loot (random options and the item book follow); its name, coloured, or "".
    std::string Give(Player* player, uint32 entry)
    {
        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) != EQUIP_ERR_OK)
        {
            ChatHandler(player->GetSession()).SendSysMessage("|cffff2020가방이 가득 차서 황금 몬스터의 장비를 받지 못했습니다.|r");
            return "";
        }
        Item* item = player->StoreNewItem(dest, entry, true, GenerateItemRandomBonusListId(entry));
        if (!item)
            return "";
        player->SendNewItem(item, 1, true, false);
        sScriptMgr->OnPlayerLootItem(player, item);
        char color[16];
        snprintf(color, sizeof(color), "|c%08x", ItemQualityColors[std::min<uint32>(item->GetTemplate()->GetQuality(), MAX_ITEM_QUALITY - 1)]);
        return std::string(color) + "[" + item->GetTemplate()->GetName(player->GetSession()->GetSessionDbLocaleIndex()) + "]|r";
    }
}

class world_golden_drops : public WorldScript
{
public:
    world_golden_drops() : WorldScript("world_golden_drops") { }
    void OnStartup() override { GoldenDrops::Load(); }
};

class player_golden_kill : public PlayerScript
{
public:
    player_golden_kill() : PlayerScript("player_golden_kill") { }

    static Player* GetRecipient(Player* killer, Creature* killed)
    {
        if (!killer->GetSession()->IsBot())
            return killer;
        Group* group = killer->GetGroup();
        if (!group)
            return nullptr;
        for (GroupReference const& ref : group->GetMembers())
        {
            Player* member = ref.GetSource();
            if (member && member->IsInWorld() && !member->GetSession()->IsBot() && member->IsWithinDistInMap(killed, 100.0f))
                return member;
        }
        return nullptr;
    }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        using namespace Golden;
        if (!killer || !killed)
            return;

        Info info;
        {
            std::lock_guard lk(Lock);
            auto itr = Monsters.find(killed->GetGUID());
            if (itr == Monsters.end())
                return;
            info = itr->second;
            Monsters.erase(itr);   // the respawn is a normal creature again
        }
        killed->SetObjectScale(killed->GetObjectScale() / info.Scale);

        Player* player = GetRecipient(killer, killed);
        if (!player)
            return;

        char const* prefix = info.Type == Kind::Golden ? "Golden." : "Elite.";
        auto key = [prefix](char const* name) { return std::string(prefix) + name; };

        uint64 gold = uint64(Cfg(key("GoldPerLevel").c_str(), info.Type == Kind::Golden ? 500 : 300)) * killed->GetLevel();   // copper
        if (gold)
            player->ModifyMoney(int64(gold));

        uint32 level = killed->GetLevel();
        uint32 stone = level >= 50 ? ITEM_STONE_HIGH : (level >= 30 ? ITEM_STONE_MID : ITEM_STONE_LOW);
        uint32 count = Cfg(key("Stones").c_str(), info.Type == Kind::Golden ? 2 : 1);
        // golden: the stones are a chance, like the rest of its loot
        if (info.Type == Kind::Golden && urand(1, 100) > Cfg("Golden.StoneChancePct", 50))
            count = 0;
        if (count)
            player->AddItem(stone, count);

        std::vector<std::string> drops;
        if (info.Type == Kind::Golden)
            for (uint32 i = 0, rolls = std::min<uint32>(Cfg("Golden.ItemRolls", 3), 10); i < rolls; ++i)
                if (urand(1, 100) <= Cfg("Golden.ItemChancePct", 50))
                    if (uint32 entry = GoldenDrops::Pick(level))
                        if (std::string name = GoldenDrops::Give(player, entry); !name.empty())
                            drops.push_back(name);

        std::string const title = info.Type == Kind::Golden ? "황금 몬스터" : "엘리트 몬스터";
        player->GetSession()->SendNotification("%s 처치!", title.c_str());
        std::string line = "|cffffd100[" + title + "]|r " + killed->GetName() + " 처치";
        if (gold)
            line += ", 보너스 " + Money(gold);
        if (count)
            line += std::string(", ") + (stone == ITEM_STONE_HIGH ? "신비한" : (stone == ITEM_STONE_MID ? "상급" : "하급")) + " 강화석 " + std::to_string(count) + "개";
        for (std::string const& drop : drops)
            line += ", " + drop;
        ChatHandler(player->GetSession()).SendSysMessage(line);
        player->PlayDirectSound(Cfg(key("Sound").c_str(), 8960), player);
    }

    // Elites give more experience (Elite.XpPct, 200 = double).
    void OnGiveXP(Player* /*player*/, uint32& amount, Unit* victim) override
    {
        if (Golden::IsKind(victim, Golden::Kind::Elite))
            amount = uint32(uint64(amount) * Golden::Cfg("Elite.XpPct", 200) / 100);
    }
};

// Elites hit harder: every hit they deal is scaled by Elite.DamagePct (200 = double).
class unit_elite_damage : public UnitScript
{
public:
    unit_elite_damage() : UnitScript("unit_elite_damage") { }

    void OnDamage(Unit* attacker, Unit* /*victim*/, uint32& damage) override
    {
        if (damage && Golden::IsKind(attacker, Golden::Kind::Elite))
            damage = uint32(std::min<uint64>(uint64(damage) * Golden::Cfg("Elite.DamagePct", 200) / 100, std::numeric_limits<uint32>::max()));
    }
};

void AddSC_custom_golden()
{
    new creature_golden_spawn();
    new player_golden_kill();
    new world_golden_drops();
    new unit_elite_damage();
}
