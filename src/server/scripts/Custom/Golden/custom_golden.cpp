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

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "Group.h"
#include "Map.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include <mutex>
#include <string>
#include <unordered_map>

namespace Golden
{
    constexpr uint32 ITEM_STONE_LOW  = 9100001;   // refine stones (custom_refine.cpp)
    constexpr uint32 ITEM_STONE_MID  = 9100002;
    constexpr uint32 ITEM_STONE_HIGH = 9100003;

    struct Info { float Scale; };
    std::mutex Lock;
    std::unordered_map<ObjectGuid, Info> Monsters;   // golden creatures now in the world

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }

    bool IsGolden(Creature const* creature)
    {
        std::lock_guard lk(Lock);
        return Monsters.count(creature->GetGUID()) != 0;
    }

    bool CanBeGolden(Creature const* c)
    {
        if (c->IsPet() || c->IsSummon() || c->IsGuardian() || c->IsTotem() || c->IsCritter() || c->IsCivilian())
            return false;
        if (c->IsDungeonBoss() || c->isWorldBoss() || c->GetNpcFlags() != 0 || c->GetCreatureType() == CREATURE_TYPE_CRITTER)
            return false;
        if (c->GetLevel() < 5 || c->IsTrigger() || !c->GetMap())
            return false;
        if (c->GetMap()->IsDungeon() && !sConfigMgr->GetBoolDefault("Golden.InDungeons", false, true))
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

    void OnCreatureAddWorld(Creature* creature) override
    {
        using namespace Golden;
        if (!sConfigMgr->GetBoolDefault("Golden.Enable", true, true) || !CanBeGolden(creature))
            return;
        if (urand(1, 10000) > Cfg("Golden.ChancePer10000", 50))   // 50 = 0.5%
            return;
        if (!creature->IsHostileToPlayers())
            return;

        float scale = float(Cfg("Golden.ScalePct", 160)) / 100.0f;
        creature->SetObjectScale(creature->GetObjectScale() * scale);
        uint64 health = creature->GetMaxHealth() * Cfg("Golden.HealthPct", 300) / 100;
        creature->SetMaxHealth(health);
        creature->SetFullHealth();
        {
            std::lock_guard lk(Lock);
            Monsters[creature->GetGUID()] = { scale };
        }
        Announce(creature, "황금 " + creature->GetName() + "이(가) 근처에 나타났습니다!", float(Cfg("Golden.AnnounceRange", 120)));
    }

    void OnCreatureRemoveWorld(Creature* creature) override
    {
        std::lock_guard lk(Golden::Lock);
        Golden::Monsters.erase(creature->GetGUID());
    }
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

        float scale = 1.0f;
        {
            std::lock_guard lk(Lock);
            auto itr = Monsters.find(killed->GetGUID());
            if (itr == Monsters.end())
                return;
            scale = itr->second.Scale;
            Monsters.erase(itr);   // the respawn is a normal creature again
        }
        killed->SetObjectScale(killed->GetObjectScale() / scale);

        Player* player = GetRecipient(killer, killed);
        if (!player)
            return;

        uint64 gold = uint64(Cfg("Golden.GoldPerLevel", 500)) * killed->GetLevel();   // copper
        player->ModifyMoney(int64(gold));

        uint32 level = killed->GetLevel();
        uint32 stone = level >= 50 ? ITEM_STONE_HIGH : (level >= 30 ? ITEM_STONE_MID : ITEM_STONE_LOW);
        uint32 count = Cfg("Golden.Stones", 2);
        if (count)
            player->AddItem(stone, count);

        player->GetSession()->SendNotification("황금 몬스터 처치!");
        std::string line = "|cffffd100[황금 몬스터]|r 보너스 " + std::to_string(gold / 10000) + "골드 " + std::to_string((gold / 100) % 100) + "실버";
        if (count)
            line += std::string(", ") + (stone == ITEM_STONE_HIGH ? "신비한" : (stone == ITEM_STONE_MID ? "상급" : "하급")) + " 강화석 " + std::to_string(count) + "개";
        ChatHandler(player->GetSession()).SendSysMessage(line);
        player->PlayDirectSound(Cfg("Golden.Sound", 8960), player);
    }
};

void AddSC_custom_golden()
{
    new creature_golden_spawn();
    new player_golden_kill();
}
