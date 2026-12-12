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

// Treasure chests for a private, offline realm.
//
//  - Now and then a creature that a player (or the player's bot) kills in the open world leaves a treasure chest
//    (gameobject 9100010, sql/custom/world/2026_12_12_02_world_custom_treasure.sql) where it fell. The chest stays a
//    few minutes; whoever opens it first (never a bot) gets the reward and the chest is gone.
//  - Reward: gold by the player's level, maybe refine stones, maybe a rare piece of gear for the player's level (which
//    gets random options, custom_affix.cpp). A rare golden chest pays much more.
//  - Settings: worldserver.conf.d/zz-treasure.conf (keys Treasure.*), ".reload config" applies them.

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "Group.h"
#include "Item.h"
#include "ItemEnchantmentMgr.h"
#include "ItemTemplate.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuaternionData.h"
#include "Random.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include "../Affix/custom_affix.h"
#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Treasure
{
    constexpr uint32 GO_TREASURE_CHEST = 9100010;
    constexpr uint32 MAX_GEAR_LEVEL = 80;   // highest required level kept for chest gear (Classic stops at 60)

    constexpr uint32 ITEM_STONE_LOW  = 9100001;   // refine stones (custom_refine.cpp)
    constexpr uint32 ITEM_STONE_MID  = 9100002;
    constexpr uint32 ITEM_STONE_HIGH = 9100003;

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }

    std::mutex Lock;
    std::unordered_set<ObjectGuid> Golden;   // chests that are golden (bigger reward)

    // Rare weapons and armor by required level, built once from the item templates.
    std::once_flag GearOnce;
    std::vector<std::vector<uint32>> GearByLevel;   // [required level] -> item ids

    void BuildGear()
    {
        GearByLevel.assign(MAX_GEAR_LEVEL + 1, {});
        for (auto const& [id, proto] : sObjectMgr->GetItemTemplateStore())
        {
            if (proto.GetQuality() != ITEM_QUALITY_RARE)
                continue;
            if (proto.GetClass() != ITEM_CLASS_WEAPON && proto.GetClass() != ITEM_CLASS_ARMOR)
                continue;
            InventoryType invType = proto.GetInventoryType();
            if (invType == INVTYPE_NON_EQUIP || invType == INVTYPE_BODY || invType == INVTYPE_TABARD)
                continue;
            if (proto.GetClass() == ITEM_CLASS_WEAPON && (proto.GetSubClass() == ITEM_SUBCLASS_WEAPON_FISHING_POLE || proto.GetSubClass() == ITEM_SUBCLASS_WEAPON_MISCELLANEOUS))
                continue;
            if (proto.GetBaseItemLevel() == 0 || proto.GetBaseRequiredLevel() < 1 || proto.GetBaseRequiredLevel() > int32(MAX_GEAR_LEVEL))
                continue;
            std::string const name = proto.GetDefaultLocaleName();
            if (name.empty() || name.find("Monster") != std::string::npos || name.find("TEST") != std::string::npos
                || name.find("Test") != std::string::npos || name.find("Deprecated") != std::string::npos || name.find("[PH]") != std::string::npos)
                continue;
            GearByLevel[proto.GetBaseRequiredLevel()].push_back(id);
        }
    }

    // A rare item whose required level is within a few levels at or below the player's.
    uint32 PickGear(uint32 level)
    {
        std::call_once(GearOnce, BuildGear);
        uint32 const range = Cfg("Treasure.ItemLevelRange", 5);
        std::vector<uint32> candidates;
        uint32 const top = std::min<uint32>(level, uint32(GearByLevel.size()) - 1);
        for (uint32 l = top >= range ? top - range : 1; l <= top; ++l)
            candidates.insert(candidates.end(), GearByLevel[l].begin(), GearByLevel[l].end());
        return candidates.empty() ? 0 : Trinity::Containers::SelectRandomContainerElement(candidates);
    }

    std::string Money(uint64 copper)
    {
        std::string text;
        if (copper >= 10000)
            text += std::to_string(copper / 10000) + "골드 ";
        text += std::to_string((copper / 100) % 100) + "실버";
        return text;
    }

    void Reward(Player* player, bool golden)
    {
        uint32 const level = player->GetLevel();
        uint32 const mult = golden ? Cfg("Treasure.GoldenMultiplier", 5) : 1;
        std::string line = std::string("|cffffd100[") + (golden ? "황금 보물 상자" : "보물 상자") + "]|r ";

        uint64 gold = uint64(Cfg("Treasure.GoldPerLevel", 500)) * level * urand(50, 150) / 100 * mult;
        if (gold)
        {
            player->ModifyMoney(int64(gold));
            line += Money(gold);
        }

        uint32 stoneChance = std::min<uint32>(100, Cfg("Treasure.StoneChancePct", 40) * (golden ? 3 : 1));
        if (urand(1, 100) <= stoneChance)
        {
            uint32 stone = level >= 50 ? ITEM_STONE_HIGH : (level >= 30 ? ITEM_STONE_MID : ITEM_STONE_LOW);
            uint32 count = urand(1, std::max<uint32>(1, Cfg("Treasure.StonesMax", 2))) * (golden ? 2 : 1);
            player->AddItem(stone, count);
            line += std::string(", ") + (stone == ITEM_STONE_HIGH ? "신비한" : (stone == ITEM_STONE_MID ? "상급" : "하급")) + " 강화석 " + std::to_string(count) + "개";
        }

        uint32 itemChance = std::min<uint32>(100, Cfg("Treasure.ItemChancePct", 20) * (golden ? 4 : 1));
        Item* gear = nullptr;
        if (urand(1, 100) <= itemChance)
        {
            if (uint32 itemId = PickGear(level))
            {
                ItemPosCountVec dest;
                if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, 1) == EQUIP_ERR_OK)
                {
                    gear = player->StoreNewItem(dest, itemId, true, GenerateItemRandomBonusListId(itemId));
                    if (gear)
                    {
                        player->SendNewItem(gear, 1, true, false);
                        line += std::string(", ") + gear->GetTemplate()->GetName(player->GetSession()->GetSessionDbLocaleIndex());
                    }
                }
                else
                    line += ", |cffff2020가방이 가득 차서 장비를 받지 못했습니다|r";
            }
        }

        ChatHandler(player->GetSession()).SendSysMessage(line);
        if (gear && Affix::IsEnabled() && Affix::CanHaveAffixes(gear))
            if (Affix::Roll(player, gear, "랜덤 옵션"))
                player->GetSession()->SendNotification("전설 옵션 획득!");
        player->PlayDirectSound(Cfg("Treasure.OpenSound", 8960), player);
    }

    bool CanSpawnAt(Creature const* killed)
    {
        Map const* map = killed->GetMap();
        if (!map || map->IsBattlegroundOrArena())
            return false;
        if (map->Instanceable() && !sConfigMgr->GetBoolDefault("Treasure.InDungeons", false, true))
            return false;
        if (killed->IsPet() || killed->IsSummon() || killed->IsCritter() || killed->IsTotem())
            return false;
        return true;
    }
}

using namespace Treasure;

struct go_custom_treasure_chest : public GameObjectAI
{
    go_custom_treasure_chest(GameObject* go) : GameObjectAI(go) { }

    ~go_custom_treasure_chest()
    {
        std::lock_guard lk(Lock);
        Golden.erase(me->GetGUID());   // a chest nobody opened
    }

    bool OnGossipHello(Player* player) override
    {
        if (player->GetSession()->IsBot())
            return true;   // bots leave the chest to the player
        if (me->GetGoState() != GO_STATE_READY || !me->isSpawned())
            return true;

        bool golden = false;
        {
            std::lock_guard lk(Lock);
            golden = Golden.erase(me->GetGUID()) != 0;
        }
        me->SetGoState(GO_STATE_ACTIVE);   // the lid opens
        Reward(player, golden);
        me->DespawnOrUnsummon(2s);
        return true;
    }
};

class player_treasure_drop : public PlayerScript
{
public:
    player_treasure_drop() : PlayerScript("player_treasure_drop") { }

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
        if (!killer || !killed || !sConfigMgr->GetBoolDefault("Treasure.Enable", true, true) || !CanSpawnAt(killed))
            return;
        if (urand(1, 10000) > Cfg("Treasure.ChancePer10000", 150))   // 150 = 1.5% of kills
            return;
        Player* player = GetRecipient(killer, killed);
        if (!player || killed->GetLevel() + 10 < player->GetLevel())
            return;   // no chests from creatures far below the player

        bool const golden = urand(1, 100) <= Cfg("Treasure.GoldenChancePct", 10);
        Position pos = killed->GetPosition();
        float const angle = rand_norm() * float(2 * M_PI);
        pos.SetOrientation(angle);
        Seconds const stay = Seconds(std::max<uint32>(30, Cfg("Treasure.StaySeconds", 300)));
        GameObject* chest = player->SummonGameObject(GO_TREASURE_CHEST, pos, QuaternionData::fromEulerAnglesZYX(angle, 0.0f, 0.0f), stay, GO_SUMMON_TIMED_DESPAWN);
        if (!chest)
            return;
        if (golden)
        {
            chest->SetObjectScale(chest->GetObjectScale() * float(Cfg("Treasure.GoldenScalePct", 180)) / 100.0f);
            std::lock_guard lk(Lock);
            Golden.insert(chest->GetGUID());
        }
        std::string const text = golden ? "황금 보물 상자가 나타났습니다!" : "보물 상자가 나타났습니다!";
        player->GetSession()->SendNotification("%s", text.c_str());
        ChatHandler(player->GetSession()).SendSysMessage("|cffffd100[" + std::string(golden ? "황금 보물 상자" : "보물 상자") + "]|r "
            + killed->GetName() + "이(가) 쓰러진 자리에 상자가 생겼습니다. " + std::to_string(stay.count() / 60) + "분 안에 열어 보세요!");
        if (uint32 sound = Cfg("Treasure.AppearSound", 888))
            player->PlayDirectSound(sound, player);
    }
};

void AddSC_custom_treasure()
{
    RegisterGameObjectAI(go_custom_treasure_chest);
    new player_treasure_drop();
}
