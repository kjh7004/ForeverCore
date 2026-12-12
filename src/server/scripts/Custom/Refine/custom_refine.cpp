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

// Ragnarok-style equipment refining (+1 .. +15) for a private, offline realm.
//
//  - The refine level lives on the item itself as one of our bonus lists (61001 .. 61015). The bonus list raises
//    the item level (stats, armor and damage scale with it) and puts "+N 강화" under the item name.
//  - The name colour follows the refine tier through a second bonus list (61101 epic, 61102 legendary,
//    61103 artifact). It is only added when it is better than the item's own quality.
//  - Weapons glow from +7 on: the enchant illusion modifier gets an existing enchant visual, so a real enchant
//    on the weapon is kept.
//  - Refine stones (9100001 .. 9100003) drop from creatures; the Refine Master (creature 9100000) does the work.
//  - Chances, failure rule, costs, colour thresholds, glow visuals, drop rates and sounds are read from
//    worldserver.conf.d/zz-refine.conf (keys Refine.*); ".reload config" applies them in game.
// Data rows: sql/custom/hotfixes/2026_12_12_00_hotfixes_custom_refine.sql, sql/custom/world/2026_12_12_00_world_custom_refine.sql

#include "ScriptMgr.h"
#include "Bag.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "CustomHooks.h"
#include "DB2Stores.h"
#include "CreatureAIImpl.h"
#include "Group.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include "custom_refine.h"
#include "../Affix/custom_affix.h"
#include "../Bounty/custom_bounty.h"
#include "../Codex/custom_codex.h"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace Refine
{
    // Hard limit: the client data (hotfix SQL) has bonus lists for +1 .. +15 only.
    constexpr uint32 MAX_REFINE_LEVEL = 15;

    constexpr uint32 ITEM_STONE_LOW  = 9100001;
    constexpr uint32 ITEM_STONE_MID  = 9100002;
    constexpr uint32 ITEM_STONE_HIGH = 9100003;

    constexpr int32 BONUS_LEVEL_FIRST = 61001;    // 61001 = +1 ... 61015 = +15
    constexpr int32 BONUS_LEVEL_LAST  = 61015;
    constexpr int32 BONUS_COLOR_EPIC      = 61101;
    constexpr int32 BONUS_COLOR_LEGENDARY = 61102;
    constexpr int32 BONUS_COLOR_ARTIFACT  = 61103;
    // Item level is its own list (hotfix 2026_12_12_05): 61300 + k raises it by k (1 .. 45), chosen so the item stays under
    // Refine.ItemLevelCap (the Classic damage / armor tables end at 100). Lists 61001-61015 only carry the "+N" name suffix.
    // Glow: a no-effect permanent enchantment per Classic weapon glow (hotfix 2026_12_12_06), ID = base + ItemVisual. The Forever
    // client ignores the enchant illusion modifier; a weapon glows from its permanent enchantment, as Crusader does.
    constexpr uint32 GLOW_ENCHANT_BASE = 9174000;
    constexpr uint32 GLOW_ENCHANT_LAST = 9174999;
    constexpr int32 BONUS_ITEM_LEVEL_BASE = 61300;
    constexpr uint32 BONUS_ITEM_LEVEL_MAX = 45;

    constexpr uint32 GOSSIP_ACTION_RULES   = 1000;
    constexpr uint32 GOSSIP_ACTION_BACK    = 1001;
    constexpr uint32 GOSSIP_ACTION_BOUNTY  = 1002;   // today's bounties (custom_bounty.cpp)
    constexpr uint32 GOSSIP_ACTION_CODEX   = 1003;   // collection books (custom_codex.cpp)
    constexpr uint32 GOSSIP_ACTION_COMBINE = 1004;   // stone combining page
    constexpr uint32 GOSSIP_ACTION_COMBINE_LOW = 1005;   // low stones -> one mid stone
    constexpr uint32 GOSSIP_ACTION_COMBINE_MID = 1006;   // mid stones -> one high stone

    // The stones' "use" spell (hotfix 2026_12_12_02): like a sharpening stone, but any item may be the target.
    constexpr uint32 SPELL_REFINE_STONE_USE = 9100100;
    // Item positions travel in the gossip action as (bag << 8) | slot, so equipped gear, the backpack and bags all fit.
    constexpr uint32 GOSSIP_ACTION_SELECT  = 0x10000;  // + position
    constexpr uint32 GOSSIP_ACTION_REFINE  = 0x20000;  // + position
    constexpr uint32 GOSSIP_ACTION_REROLL  = 0x30000;  // + position: new random options (custom_affix.cpp) for gold
    constexpr uint32 GOSSIP_ACTION_POS_END = 0x10000;

    constexpr uint32 MakePos(uint8 bag, uint8 slot) { return (uint32(bag) << 8) | slot; }
    constexpr uint8 PosBag(uint32 pos) { return uint8(pos >> 8); }
    constexpr uint8 PosSlot(uint32 pos) { return uint8(pos & 0xFF); }

    enum FailMode : uint32
    {
        FAIL_KEEP  = 0,    // nothing but the stone is lost
        FAIL_DOWN  = 1,    // one level down
        FAIL_RESET = 2     // back to +0
    };

    // Every number the player may want to tune. Read from worldserver.conf.d/zz-refine.conf on every use,
    // so ".reload config" in game applies a change without a restart.
    struct Settings
    {
        bool Enabled = true;
        uint32 MaxLevel = 15;
        std::array<uint32, MAX_REFINE_LEVEL + 1> Chance = { 0, 100, 100, 100, 100, 90, 85, 80, 70, 60, 50, 45, 40, 35, 30, 25 };
        uint32 FailMode = FAIL_DOWN;
        uint32 FailSafeLevel = 4;          // failing at or below this level never loses a level
        uint32 CostCopper = 500;           // cost = CostCopper * target level * target level
        uint32 MidStoneFrom = 8;
        uint32 HighStoneFrom = 13;
        uint32 EpicFrom = 7;
        uint32 LegendaryFrom = 12;
        uint32 ArtifactFrom = 15;
        std::vector<std::pair<uint32, uint32>> Glow = { { 7, 1894 }, { 10, 1898 }, { 13, 803 }, { 15, 1900 } };   // from level, enchant
        uint32 DropLow = 60;               // per mille, per kill
        uint32 DropMid = 20;
        uint32 DropHigh = 4;
        uint32 DropMidMinCreatureLevel = 30;
        uint32 DropHighMinCreatureLevel = 50;
        uint32 DropEliteMultiplier = 3;
        bool DropBossStone = true;
        uint32 SoundSuccess = 888;
        uint32 SoundGreatSuccess = 8960;
        uint32 SoundGreatFrom = 10;
        uint32 SoundFail = 847;
        std::array<uint32, MAX_REFINE_LEVEL + 1> ItemLevel = { 0, 1, 2, 3, 4, 6, 8, 10, 13, 16, 19, 23, 27, 32, 38, 45 };
        uint32 ItemLevelCap = 100;
        bool CombineEnabled = true;
        uint32 CombineCount = 3;           // stones of one grade for one of the next grade
    };

    std::vector<uint32> ParseNumbers(std::string const& text)
    {
        std::vector<uint32> numbers;
        std::string current;
        for (char c : text + ",")
        {
            if (c >= '0' && c <= '9')
                current += c;
            else if (!current.empty())
            {
                numbers.push_back(uint32(std::stoul(current)));
                current.clear();
            }
        }
        return numbers;
    }

    Settings LoadSettings()
    {
        Settings s;
        auto u = [](char const* name, uint32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, int32(def), true))); };

        s.Enabled = sConfigMgr->GetBoolDefault("Refine.Enable", s.Enabled, true);
        s.MaxLevel = std::clamp<uint32>(u("Refine.MaxLevel", s.MaxLevel), 1, MAX_REFINE_LEVEL);

        std::vector<uint32> chances = ParseNumbers(sConfigMgr->GetStringDefault("Refine.Chance", "", true));
        for (std::size_t i = 0; i < chances.size() && i < MAX_REFINE_LEVEL; ++i)
            s.Chance[i + 1] = std::min<uint32>(chances[i], 100);

        s.FailMode = std::min<uint32>(u("Refine.FailMode", s.FailMode), FAIL_RESET);
        s.FailSafeLevel = u("Refine.FailSafeLevel", s.FailSafeLevel);
        s.CostCopper = u("Refine.Cost", s.CostCopper);
        s.MidStoneFrom = u("Refine.Stone.MidFrom", s.MidStoneFrom);
        s.HighStoneFrom = u("Refine.Stone.HighFrom", s.HighStoneFrom);
        s.EpicFrom = u("Refine.Color.EpicFrom", s.EpicFrom);
        s.LegendaryFrom = u("Refine.Color.LegendaryFrom", s.LegendaryFrom);
        s.ArtifactFrom = u("Refine.Color.ArtifactFrom", s.ArtifactFrom);

        std::vector<uint32> glow = ParseNumbers(sConfigMgr->GetStringDefault("Refine.Glow", "", true));
        if (glow.size() >= 2)
        {
            s.Glow.clear();
            for (std::size_t i = 0; i + 1 < glow.size(); i += 2)
                s.Glow.emplace_back(glow[i], glow[i + 1]);
        }

        s.DropLow = u("Refine.Drop.Low", s.DropLow);
        s.DropMid = u("Refine.Drop.Mid", s.DropMid);
        s.DropHigh = u("Refine.Drop.High", s.DropHigh);
        s.DropMidMinCreatureLevel = u("Refine.Drop.MidMinCreatureLevel", s.DropMidMinCreatureLevel);
        s.DropHighMinCreatureLevel = u("Refine.Drop.HighMinCreatureLevel", s.DropHighMinCreatureLevel);
        s.DropEliteMultiplier = u("Refine.Drop.EliteMultiplier", s.DropEliteMultiplier);
        s.DropBossStone = sConfigMgr->GetBoolDefault("Refine.Drop.BossStone", s.DropBossStone, true);
        s.SoundSuccess = u("Refine.Sound.Success", s.SoundSuccess);
        s.SoundGreatSuccess = u("Refine.Sound.GreatSuccess", s.SoundGreatSuccess);
        s.SoundGreatFrom = u("Refine.Sound.GreatFrom", s.SoundGreatFrom);
        s.SoundFail = u("Refine.Sound.Fail", s.SoundFail);
        std::vector<uint32> itemLevels = ParseNumbers(sConfigMgr->GetStringDefault("Refine.ItemLevel", "", true));
        for (std::size_t i = 0; i < itemLevels.size() && i < MAX_REFINE_LEVEL; ++i)
            s.ItemLevel[i + 1] = std::min<uint32>(itemLevels[i], BONUS_ITEM_LEVEL_MAX);
        s.ItemLevelCap = u("Refine.ItemLevelCap", s.ItemLevelCap);
        s.CombineEnabled = sConfigMgr->GetBoolDefault("Refine.Combine.Enable", s.CombineEnabled, true);
        s.CombineCount = std::max<uint32>(2, u("Refine.Combine.Count", s.CombineCount));
        return s;
    }

    uint32 GetStoneFor(Settings const& s, uint32 targetLevel)
    {
        if (targetLevel >= s.HighStoneFrom)
            return ITEM_STONE_HIGH;
        if (targetLevel >= s.MidStoneFrom)
            return ITEM_STONE_MID;
        return ITEM_STONE_LOW;
    }

    char const* GetStoneName(uint32 stone)
    {
        switch (stone)
        {
            case ITEM_STONE_LOW:  return "하급 강화석";
            case ITEM_STONE_MID:  return "상급 강화석";
            default:              return "신비한 강화석";
        }
    }

    uint64 GetCostFor(Settings const& s, uint32 targetLevel)
    {
        return uint64(s.CostCopper) * targetLevel * targetLevel;
    }

    uint32 GetTierQuality(Settings const& s, uint32 level)
    {
        if (level >= s.ArtifactFrom)
            return ITEM_QUALITY_ARTIFACT;
        if (level >= s.LegendaryFrom)
            return ITEM_QUALITY_LEGENDARY;
        if (level >= s.EpicFrom)
            return ITEM_QUALITY_EPIC;
        return ITEM_QUALITY_RARE;
    }

    int32 GetColorBonus(uint32 quality)
    {
        switch (quality)
        {
            case ITEM_QUALITY_EPIC:      return BONUS_COLOR_EPIC;
            case ITEM_QUALITY_LEGENDARY: return BONUS_COLOR_LEGENDARY;
            case ITEM_QUALITY_ARTIFACT:  return BONUS_COLOR_ARTIFACT;
            default:                     return 0;
        }
    }

    uint32 GetGlowFor(Settings const& s, uint32 level)
    {
        uint32 enchant = 0;
        uint32 bestFrom = 0;
        for (auto const& [from, enchantId] : s.Glow)
            if (level >= from && from >= bestFrom)
            {
                bestFrom = from;
                enchant = enchantId;
            }
        return enchant;
    }

    bool IsOurBonus(int32 bonusListId)
    {
        return (bonusListId >= BONUS_LEVEL_FIRST && bonusListId <= BONUS_LEVEL_LAST)
            || (bonusListId > BONUS_ITEM_LEVEL_BASE && bonusListId <= BONUS_ITEM_LEVEL_BASE + int32(BONUS_ITEM_LEVEL_MAX))
            || bonusListId == BONUS_COLOR_EPIC || bonusListId == BONUS_COLOR_LEGENDARY || bonusListId == BONUS_COLOR_ARTIFACT;
    }

    uint32 GetLevel(Item const* item)
    {
        for (int32 bonusListId : item->GetBonusListIDs())
            if (bonusListId >= BONUS_LEVEL_FIRST && bonusListId <= BONUS_LEVEL_LAST)
                return uint32(bonusListId - BONUS_LEVEL_FIRST + 1);
        return 0;
    }

    bool IsRefinable(Item const* item)
    {
        ItemTemplate const* proto = item->GetTemplate();
        if (!proto || proto->GetQuality() < ITEM_QUALITY_RARE)
            return false;
        if (proto->GetClass() != ITEM_CLASS_WEAPON && proto->GetClass() != ITEM_CLASS_ARMOR)
            return false;
        InventoryType invType = proto->GetInventoryType();
        return invType != INVTYPE_NON_EQUIP && invType != INVTYPE_BODY && invType != INVTYPE_TABARD;
    }

    std::string GetItemName(Player const* player, Item const* item)
    {
        return item->GetTemplate()->GetName(player->GetSession()->GetSessionDbLocaleIndex());
    }

    // Puts the item to refine level 'level': swaps our bonus lists, the weapon glow and re-applies the stats.
    void SetLevel(Settings const& s, Player* player, Item* item, uint32 level)
    {
        std::vector<int32> bonusListIds;
        for (int32 bonusListId : item->GetBonusListIDs())
            if (!IsOurBonus(bonusListId))
                bonusListIds.push_back(bonusListId);

        if (level > 0)
        {
            bonusListIds.push_back(BONUS_LEVEL_FIRST + int32(level) - 1);
            uint32 const baseItemLevel = item->GetTemplate()->GetBaseItemLevel();
            uint32 add = std::min(s.ItemLevel[std::min(level, MAX_REFINE_LEVEL)], BONUS_ITEM_LEVEL_MAX);
            add = baseItemLevel < s.ItemLevelCap ? std::min(add, s.ItemLevelCap - baseItemLevel) : 0;
            if (add)
                bonusListIds.push_back(BONUS_ITEM_LEVEL_BASE + int32(add));
            uint32 tierQuality = GetTierQuality(s, level);
            if (tierQuality > item->GetTemplate()->GetQuality())
                if (int32 colorBonus = GetColorBonus(tierQuality))
                    bonusListIds.push_back(colorBonus);
        }

        bool const equipped = item->IsEquipped();
        uint8 const slot = item->GetSlot();
        if (equipped)
            player->_ApplyItemMods(item, slot, false);

        item->SetBonuses(bonusListIds);

        if (item->GetTemplate()->GetClass() == ITEM_CLASS_WEAPON)
        {
            uint32 const glow = GetGlowFor(s, level);
            item->SetModifier(ITEM_MODIFIER_ENCHANT_ILLUSION_ALL_SPECS, glow);

            // the glow the client draws: our "강화의 빛" in the permanent slot, unless the weapon has a real enchantment there
            uint32 glowEnchant = 0;
            if (SpellItemEnchantmentEntry const* source = sSpellItemEnchantmentStore.LookupEntry(glow))
                if (source->ItemVisual && sSpellItemEnchantmentStore.LookupEntry(GLOW_ENCHANT_BASE + source->ItemVisual))
                    glowEnchant = GLOW_ENCHANT_BASE + source->ItemVisual;
            uint32 const current = item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT);
            if ((!current || (current >= GLOW_ENCHANT_BASE && current <= GLOW_ENCHANT_LAST)) && current != glowEnchant)
                item->SetEnchantment(PERM_ENCHANTMENT_SLOT, glowEnchant, 0, 0);   // between the _ApplyItemMods calls, which handle enchantments
        }

        if (equipped)
        {
            player->_ApplyItemMods(item, slot, true);
            player->SetVisibleItemSlot(slot, item);
        }

        item->SetState(ITEM_CHANGED, player);
    }

    char const* GetLevelColor(Settings const& s, uint32 level)
    {
        switch (GetTierQuality(s, level))
        {
            case ITEM_QUALITY_ARTIFACT:  return "|cffe6cc80";
            case ITEM_QUALITY_LEGENDARY: return "|cffff8000";
            case ITEM_QUALITY_EPIC:      return "|cffa335ee";
            default:                     return "|cff0070dd";
        }
    }

    // Every refinable item the player carries: equipped first, then the backpack, then the bags.
    std::vector<std::pair<uint32, Item*>> GetRefinableItems(Player* player)
    {
        std::vector<std::pair<uint32, Item*>> items;
        auto add = [&](uint8 bag, uint8 slot)
        {
            if (Item* item = player->GetItemByPos(bag, slot))
                if (IsRefinable(item))
                    items.emplace_back(MakePos(bag, slot), item);
        };
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            add(INVENTORY_SLOT_BAG_0, slot);
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            add(INVENTORY_SLOT_BAG_0, slot);
        for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
            if (Bag* container = player->GetBagByPos(bag))
                for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                    add(bag, uint8(slot));
        return items;
    }

    Item* GetRefinableAt(Player* player, uint32 pos)
    {
        Item* item = player->GetItemByPos(PosBag(pos), PosSlot(pos));
        return item && IsRefinable(item) ? item : nullptr;
    }

    // A menu label from worldserver.conf.d/zz-refine.conf (Refine.Text.<key>), so the words change with ".reload config".
    std::string Text(char const* key, char const* def)
    {
        return sConfigMgr->GetStringDefault(std::string("Refine.Text.") + key, def, true);
    }

    std::string MoneyText(uint64 copper)
    {
        std::string text;
        if (copper >= 10000)
            text += std::to_string(copper / 10000) + "골드";
        if ((copper / 100) % 100)
            text += (text.empty() ? "" : " ") + std::to_string((copper / 100) % 100) + "실버";
        if (text.empty())
            text = std::to_string(copper) + "코퍼";
        return text;
    }

    uint32 GetItemRefineLevel(Item const* item)
    {
        return GetLevel(item);
    }

    void SetItemRefineLevel(Player* player, Item* item, uint32 level)
    {
        Settings const s = LoadSettings();
        SetLevel(s, player, item, std::min(level, s.MaxLevel));
    }

    enum class RefineOutcome { NotPossible, Success, Fail };

    // One refine try on 'item' with the stone its next level needs and the gold. 'requiredStone' set: the player used
    // that stone on the item (right click), so it must be the one this level needs.
    RefineOutcome TryRefine(Player* player, Item* item, Settings const& s, uint32 requiredStone = 0)
    {
        ChatHandler handler(player->GetSession());
        if (!s.Enabled)
        {
            handler.SendSysMessage("|cffff2020지금은 강화를 쉬고 있습니다.|r");
            return RefineOutcome::NotPossible;
        }
        if (!item || !IsRefinable(item))
        {
            handler.SendSysMessage("|cffff2020희귀(파란색) 이상 무기·방어구·장신구만 강화할 수 있습니다.|r");
            return RefineOutcome::NotPossible;
        }

        uint32 level = GetLevel(item);
        if (level >= s.MaxLevel)
        {
            handler.SendSysMessage("|cffff2020이미 최대 단계입니다.|r");
            return RefineOutcome::NotPossible;
        }

        uint32 target = level + 1;
        uint32 stone = GetStoneFor(s, target);
        uint64 cost = GetCostFor(s, target);

        if (requiredStone && requiredStone != stone)
        {
            handler.PSendSysMessage("|cffff2020+%u 강화에는 %s이(가) 필요합니다.|r", target, GetStoneName(stone));
            return RefineOutcome::NotPossible;
        }
        if (!player->HasItemCount(stone, 1))
        {
            handler.PSendSysMessage("|cffff2020%s이(가) 부족합니다.|r", GetStoneName(stone));
            return RefineOutcome::NotPossible;
        }
        if (!player->HasEnoughMoney(cost))
        {
            handler.PSendSysMessage("|cffff2020골드가 부족합니다. (%s 필요)|r", MoneyText(cost).c_str());
            return RefineOutcome::NotPossible;
        }

        player->DestroyItemCount(stone, 1, true);
        player->ModifyMoney(-int64(cost));

        std::string name = GetItemName(player, item);
        if (urand(1, 100) <= s.Chance[target])
        {
            SetLevel(s, player, item, target);
            handler.PSendSysMessage("%s강화 성공! %s +%u|r", GetLevelColor(s, target), name.c_str(), target);
            if (target >= s.SoundGreatFrom)
                player->GetSession()->SendNotification("강화 성공! +%u", target);
            player->PlayDirectSound(target >= s.SoundGreatFrom ? s.SoundGreatSuccess : s.SoundSuccess, player);
            return RefineOutcome::Success;
        }

        uint32 newLevel = level;
        if (level > s.FailSafeLevel)
        {
            if (s.FailMode == FAIL_DOWN)
                newLevel = level - 1;
            else if (s.FailMode == FAIL_RESET)
                newLevel = 0;
        }
        if (newLevel != level)
            SetLevel(s, player, item, newLevel);
        handler.PSendSysMessage("|cffff2020강화 실패... %s +%u|r", name.c_str(), newLevel);
        player->PlayDirectSound(s.SoundFail, player);
        return RefineOutcome::Fail;
    }

    // CombineCount stones of 'stone' become one stone of the next grade.
    bool TryCombine(Player* player, Settings const& s, uint32 stone)
    {
        ChatHandler handler(player->GetSession());
        uint32 const next = stone == ITEM_STONE_LOW ? ITEM_STONE_MID : (stone == ITEM_STONE_MID ? ITEM_STONE_HIGH : 0);
        if (!s.CombineEnabled || !next)
        {
            handler.SendSysMessage(next ? "|cffff2020지금은 합성을 쉬고 있습니다.|r" : "|cffff2020신비한 강화석은 더 합성할 수 없습니다.|r");
            return false;
        }
        if (!player->HasItemCount(stone, s.CombineCount))
        {
            handler.PSendSysMessage("|cffff2020합성하려면 %s %u개가 필요합니다. (지금 %u개)|r", GetStoneName(stone), s.CombineCount, player->GetItemCount(stone));
            return false;
        }
        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, next, 1) != EQUIP_ERR_OK && player->GetItemCount(stone) > s.CombineCount)
        {
            handler.SendSysMessage("|cffff2020가방에 빈 칸이 없습니다.|r");
            return false;
        }
        player->DestroyItemCount(stone, s.CombineCount, true);
        player->AddItem(next, 1);
        handler.PSendSysMessage("|cff00ff00합성 성공!|r %s %u개 -> %s 1개", GetStoneName(stone), s.CombineCount, GetStoneName(next));
        player->PlayDirectSound(s.SoundSuccess, player);
        return true;
    }

    bool IsStone(uint32 entry) { return entry == ITEM_STONE_LOW || entry == ITEM_STONE_MID || entry == ITEM_STONE_HIGH; }
}

using namespace Refine;

struct npc_refine_master : public ScriptedAI
{
    npc_refine_master(Creature* creature) : ScriptedAI(creature) { }

    void ShowMain(Player* player, Settings const& s)
    {
        ClearGossipMenuFor(player);
        std::vector<std::pair<uint32, Item*>> const items = GetRefinableItems(player);
        // The gossip window holds at most GOSSIP_MAX_MENU_ITEMS lines; keep room for "too many", rules, bounty, books, combine.
        std::size_t const maxShown = GOSSIP_MAX_MENU_ITEMS - 5;
        std::size_t shown = 0;
        for (auto const& [pos, item] : items)
        {
            if (shown++ >= maxShown)
            {
                AddGossipItemFor(player, GossipOptionNpc::None, "...장비가 너무 많아 일부만 보입니다.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
                break;
            }
            uint32 level = GetLevel(item);
            std::string text = std::string(item->IsEquipped() ? "[착용] " : "[가방] ")
                + GetLevelColor(s, level) + "+" + std::to_string(level) + " " + GetItemName(player, item) + "|r";
            if (level >= s.MaxLevel)
                text += " (최대)";
            AddGossipItemFor(player, GossipOptionNpc::None, text, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_SELECT + pos);
        }
        if (items.empty())
        {
            AddGossipItemFor(player, GossipOptionNpc::None, "|cffff2020강화할 수 있는 장비가 없습니다.|r", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
            AddGossipItemFor(player, GossipOptionNpc::None, "희귀(파란색) 이상 무기·방어구를 착용하거나 가방에 넣어 오세요.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        }
        AddGossipItemFor(player, GossipOptionNpc::None, Text("Rules", "강화 규칙 보기"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_RULES);
        if (Bounty::IsEnabled())
            AddGossipItemFor(player, GossipOptionNpc::None, "|cffffd100" + Text("Bounty", "현상금 보기") + "|r", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BOUNTY);
        if (Codex::IsEnabled())
            AddGossipItemFor(player, GossipOptionNpc::None, "|cff00ccff" + Text("Codex", "도감 보기") + "|r", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_CODEX);
        if (s.CombineEnabled)
            AddGossipItemFor(player, GossipOptionNpc::None, Text("Combine", "강화석 합성"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_COMBINE);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void ShowCodex(Player* player)
    {
        ClearGossipMenuFor(player);
        AddGossipItemFor(player, GossipOptionNpc::None, "|cff00ccff[도감]|r 채울수록 모든 능력치가 오릅니다", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_CODEX);
        for (std::string const& line : Codex::GetLines(player))
            AddGossipItemFor(player, GossipOptionNpc::None, line, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_CODEX);
        AddGossipItemFor(player, GossipOptionNpc::None, Text("Back", "돌아가기"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void ShowBounty(Player* player)
    {
        ClearGossipMenuFor(player);
        AddGossipItemFor(player, GossipOptionNpc::None, "|cffffd100[현상금]|r 몬스터 종류별 사냥 의뢰", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BOUNTY);
        for (std::string const& line : Bounty::GetLines(player))
            AddGossipItemFor(player, GossipOptionNpc::None, line, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BOUNTY);
        AddGossipItemFor(player, GossipOptionNpc::None, Text("Back", "돌아가기"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void ShowItem(Player* player, Settings const& s, uint32 pos)
    {
        Item* item = GetRefinableAt(player, pos);
        if (!item)
        {
            ShowMain(player, s);
            return;
        }

        ClearGossipMenuFor(player);
        uint32 level = GetLevel(item);
        if (level >= s.MaxLevel)
        {
            AddGossipItemFor(player, GossipOptionNpc::None, "이 장비는 이미 최대 단계입니다.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        }
        else
        {
            uint32 target = level + 1;
            uint32 stone = GetStoneFor(s, target);
            uint64 cost = GetCostFor(s, target);
            std::string info = "+" + std::to_string(level) + " -> +" + std::to_string(target)
                + "  성공 확률 " + std::to_string(s.Chance[target]) + "%";
            AddGossipItemFor(player, GossipOptionNpc::None, info, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_SELECT + pos);
            std::string need = std::string("필요: ") + GetStoneName(stone) + " 1개 (가진 개수 "
                + std::to_string(player->GetItemCount(stone)) + ")";
            AddGossipItemFor(player, GossipOptionNpc::None, need, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_SELECT + pos);
            if (s.Chance[target] < 100 && level > s.FailSafeLevel && s.FailMode != FAIL_KEEP)
            {
                char const* warning = s.FailMode == FAIL_RESET ? "|cffff2020실패하면 +0으로 돌아갑니다.|r" : "|cffff2020실패하면 한 단계 내려갑니다.|r";
                AddGossipItemFor(player, GossipOptionNpc::None, warning, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_SELECT + pos);
            }

            std::string popup = GetItemName(player, item) + " 을(를) +" + std::to_string(target) + " 으로 강화할까요?";
            AddGossipItemFor(player, GossipOptionNpc::None, "|cff00ff00" + Text("Refine", "강화한다") + "|r", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_REFINE + pos, popup, cost, false);
        }

        if (Affix::IsEnabled() && Affix::CanHaveAffixes(item))
        {
            std::vector<std::string> affixes = Affix::GetAffixNames(item);
            if (affixes.empty())
                AddGossipItemFor(player, GossipOptionNpc::None, Text("Affix", "발동 효과") + ": 없음", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_SELECT + pos);
            for (std::string const& affix : affixes)
                AddGossipItemFor(player, GossipOptionNpc::None, Text("Affix", "발동 효과") + ": |cff1eff00" + affix + "|r", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_SELECT + pos);
            if (Affix::IsRerollEnabled())
            {
                uint64 rerollCost = Affix::GetRerollCost(item);
                std::string popup = GetItemName(player, item) + " 의 " + Text("Affix", "발동 효과") + "을(를) 바꿀까요? 지금 것은 사라집니다.";
                AddGossipItemFor(player, GossipOptionNpc::None, "|cff00ccff" + Text("Reroll", "발동 효과 변경") + "|r (" + MoneyText(rerollCost) + ")",
                    GOSSIP_SENDER_MAIN, GOSSIP_ACTION_REROLL + pos, popup, rerollCost, false);
            }
        }
        AddGossipItemFor(player, GossipOptionNpc::None, Text("Back", "돌아가기"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    // The rules as lines of the gossip window itself (each line just shows this page again).
    void ShowRules(Player* player, Settings const& s)
    {
        ClearGossipMenuFor(player);
        auto line = [&](std::string const& text) { AddGossipItemFor(player, GossipOptionNpc::None, text, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_RULES); };

        line("|cffffd100[강화 규칙]|r 희귀(파란색) 이상 무기·방어구, 최대 +" + std::to_string(s.MaxLevel));
        for (uint32 from = 1; from <= s.MaxLevel; from += 5)
        {
            std::string chances = "성공 확률 ";
            for (uint32 level = from; level < from + 5 && level <= s.MaxLevel; ++level)
                chances += " +" + std::to_string(level) + " " + std::to_string(s.Chance[level]) + "%";
            line(chances);
        }
        line("하급 강화석: +1~+" + std::to_string(s.MidStoneFrom - 1));
        line("상급 강화석: +" + std::to_string(s.MidStoneFrom) + "~+" + std::to_string(s.HighStoneFrom - 1));
        line("신비한 강화석: +" + std::to_string(s.HighStoneFrom) + "부터");
        if (s.FailMode == FAIL_KEEP)
            line("실패하면 강화석과 골드만 잃습니다.");
        else
            line(std::string("|cffff2020실패하면 ") + (s.FailMode == FAIL_RESET ? "+0으로 돌아갑니다" : "한 단계 내려갑니다")
                + " (+" + std::to_string(s.FailSafeLevel) + "까지는 안전)|r");
        line("이름 색: +" + std::to_string(s.EpicFrom) + " 보라, +" + std::to_string(s.LegendaryFrom) + " 주황, +"
            + std::to_string(s.ArtifactFrom) + " 금색");
        AddGossipItemFor(player, GossipOptionNpc::None, Text("Back", "돌아가기"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void DoRefine(Player* player, Settings const& s, uint32 pos)
    {
        CloseGossipMenuFor(player);
        Item* item = GetRefinableAt(player, pos);
        if (!item)
            return;
        RefineOutcome outcome = TryRefine(player, item, s);
        if (outcome == RefineOutcome::Success)
            me->HandleEmoteCommand(EMOTE_ONESHOT_CHEER);
        else if (outcome == RefineOutcome::Fail)
            me->HandleEmoteCommand(EMOTE_ONESHOT_CRY);
    }

    void ShowCombine(Player* player, Settings const& s)
    {
        ClearGossipMenuFor(player);
        AddGossipItemFor(player, GossipOptionNpc::None, "|cffffd100[강화석 합성]|r 같은 강화석 " + std::to_string(s.CombineCount) + "개 -> 한 단계 위 1개",
            GOSSIP_SENDER_MAIN, GOSSIP_ACTION_COMBINE);
        AddGossipItemFor(player, GossipOptionNpc::None, "하급 강화석 " + std::to_string(s.CombineCount) + "개 -> 상급 강화석 1개 (가진 하급 "
            + std::to_string(player->GetItemCount(ITEM_STONE_LOW)) + "개)", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_COMBINE_LOW);
        AddGossipItemFor(player, GossipOptionNpc::None, "상급 강화석 " + std::to_string(s.CombineCount) + "개 -> 신비한 강화석 1개 (가진 상급 "
            + std::to_string(player->GetItemCount(ITEM_STONE_MID)) + "개)", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_COMBINE_MID);
        AddGossipItemFor(player, GossipOptionNpc::None, "강화석을 오른쪽 클릭하고 같은 강화석을 클릭해도 합성됩니다", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_COMBINE);
        AddGossipItemFor(player, GossipOptionNpc::None, Text("Back", "돌아가기"), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_BACK);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void DoReroll(Player* player, Settings const& s, uint32 pos)
    {
        Item* item = GetRefinableAt(player, pos);
        if (!item || !Affix::IsRerollEnabled() || !Affix::CanHaveAffixes(item))
        {
            ShowMain(player, s);
            return;
        }
        uint64 cost = Affix::GetRerollCost(item);
        if (!player->HasEnoughMoney(cost))
        {
            ChatHandler(player->GetSession()).SendSysMessage("|cffff2020골드가 부족합니다.|r");
            ShowItem(player, s, pos);
            return;
        }
        player->ModifyMoney(-int64(cost));
        if (Affix::Reroll(player, item))
        {
            player->GetSession()->SendNotification("전설 옵션!");
            player->PlayDirectSound(s.SoundGreatSuccess, player);
            me->HandleEmoteCommand(EMOTE_ONESHOT_CHEER);
        }
        else
            player->PlayDirectSound(s.SoundSuccess, player);
        ShowItem(player, s, pos);   // stay on the item: easy to roll again
    }

    bool OnGossipHello(Player* player) override
    {
        Settings const s = LoadSettings();
        InitGossipMenuFor(player, 0);
        if (!s.Enabled)
        {
            ChatHandler(player->GetSession()).SendSysMessage("지금은 강화를 쉬고 있습니다.");
            CloseGossipMenuFor(player);
            return true;
        }
        ShowMain(player, s);
        return true;
    }

    bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        Settings const s = LoadSettings();
        uint32 const action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);

        if (!s.Enabled)
            CloseGossipMenuFor(player);
        else if (action == GOSSIP_ACTION_RULES)
            ShowRules(player, s);
        else if (action == GOSSIP_ACTION_BACK)
            ShowMain(player, s);
        else if (action == GOSSIP_ACTION_BOUNTY)
            ShowBounty(player);
        else if (action == GOSSIP_ACTION_CODEX)
            ShowCodex(player);
        else if (action == GOSSIP_ACTION_COMBINE)
            ShowCombine(player, s);
        else if (action == GOSSIP_ACTION_COMBINE_LOW || action == GOSSIP_ACTION_COMBINE_MID)
        {
            TryCombine(player, s, action == GOSSIP_ACTION_COMBINE_LOW ? ITEM_STONE_LOW : ITEM_STONE_MID);
            ShowCombine(player, s);
        }
        else if (action >= GOSSIP_ACTION_REROLL && action < GOSSIP_ACTION_REROLL + GOSSIP_ACTION_POS_END)
            DoReroll(player, s, action - GOSSIP_ACTION_REROLL);
        else if (action >= GOSSIP_ACTION_REFINE && action < GOSSIP_ACTION_REFINE + GOSSIP_ACTION_POS_END)
            DoRefine(player, s, action - GOSSIP_ACTION_REFINE);
        else if (action >= GOSSIP_ACTION_SELECT && action < GOSSIP_ACTION_SELECT + GOSSIP_ACTION_POS_END)
            ShowItem(player, s, action - GOSSIP_ACTION_SELECT);
        else
            CloseGossipMenuFor(player);
        return true;
    }
};

// Refine stones drop from creatures. Bots never get them: when a bot makes the kill, the first real player of its
// group nearby gets the roll instead.
class player_refine_stone_drops : public PlayerScript
{
public:
    player_refine_stone_drops() : PlayerScript("player_refine_stone_drops") { }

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
        if (!killer || !killed || killed->GetCreatureType() == CREATURE_TYPE_CRITTER)
            return;

        Player* player = GetRecipient(killer, killed);
        if (!player)
            return;

        Settings const s = LoadSettings();
        if (!s.Enabled)
            return;

        uint32 creatureLevel = killed->GetLevel();
        if (creatureLevel + 5 < player->GetLevel())   // grey creatures give nothing
            return;

        uint32 stone = 0;
        if (s.DropBossStone && (killed->IsDungeonBoss() || killed->isWorldBoss()))
            stone = creatureLevel >= s.DropHighMinCreatureLevel ? ITEM_STONE_HIGH
                : (creatureLevel >= s.DropMidMinCreatureLevel ? ITEM_STONE_MID : ITEM_STONE_LOW);
        else
        {
            uint32 const multiplier = killed->IsElite() ? s.DropEliteMultiplier : 1;
            uint32 const high = creatureLevel >= s.DropHighMinCreatureLevel ? s.DropHigh * multiplier : 0;
            uint32 const mid = creatureLevel >= s.DropMidMinCreatureLevel ? s.DropMid * multiplier : 0;
            uint32 const low = s.DropLow * multiplier;

            // per mille, one stone at most
            uint32 roll = urand(1, 1000);
            if (roll <= high)
                stone = ITEM_STONE_HIGH;
            else if (roll <= high + mid)
                stone = ITEM_STONE_MID;
            else if (roll <= high + mid + low)
                stone = ITEM_STONE_LOW;
        }

        if (!stone)
            return;

        if (player->AddItem(stone, 1))
            ChatHandler(player->GetSession()).PSendSysMessage("|cff1eff00%s을(를) 얻었습니다.|r", GetStoneName(stone));
    }
};

// The stones themselves: right click a stone, then click a piece of gear to refine it, or a stone of the same grade to
// combine. The client sends the use with the clicked item as the target (spell 9100100 has no item class limit); the
// script does the work and the spell itself is never cast.
class item_refine_stone : public ItemScript
{
public:
    item_refine_stone() : ItemScript("item_refine_stone") { }

    bool OnUse(Player* player, Item* item, SpellCastTargets const& targets, ObjectGuid castId) override
    {
        Settings const s = LoadSettings();
        uint32 const stone = item->GetEntry();
        Item* target = targets.GetItemTarget();

        if (!target)
            ChatHandler(player->GetSession()).SendSysMessage("|cffffd100[강화석]|r 강화할 장비나, 합성할 같은 강화석을 클릭하세요.");
        else if (IsStone(target->GetEntry()))
        {
            if (target->GetEntry() == stone)
                TryCombine(player, s, stone);
            else
                ChatHandler(player->GetSession()).SendSysMessage("|cffff2020같은 강화석끼리만 합성할 수 있습니다.|r");
        }
        else
            TryRefine(player, target, s, stone);

        // the client greyed the stone while waiting for the cast: tell it the cast is over, without an error text
        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(SPELL_REFINE_STONE_USE, DIFFICULTY_NONE))
            Spell::SendCastResult(player, spellInfo, {}, castId, SPELL_FAILED_DONT_REPORT);
        return true;   // handled: no spell cast
    }
};

// At login, refined gear is set again: picks up a changed Refine.ItemLevel / ItemLevelCap and fixes items refined before
// the item level got its own bonus lists.
class player_refine_login : public PlayerScript
{
public:
    player_refine_login() : PlayerScript("player_refine_login") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (player->GetSession()->IsBot())
            return;
        Settings const s = LoadSettings();
        for (auto const& [pos, item] : GetRefinableItems(player))
            if (uint32 level = GetLevel(item))
                SetLevel(s, player, item, std::min(level, s.MaxLevel));
    }
};

void AddSC_custom_refine()
{
    new player_refine_login();
    new item_refine_stone();
    RegisterCreatureAI(npc_refine_master);
    new player_refine_stone_drops();

    // Raid squads of the bot module come in refined gear with random options (Playerbot.World.Squad.*).
    CustomHooks::GearUpRaider = [](Player* bot, uint32 minLevel, uint32 maxLevel)
    {
        if (!bot || !maxLevel)
            return;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item || !item->GetTemplate())
                continue;
            uint32 const itemClass = item->GetTemplate()->GetClass();
            if (itemClass != ITEM_CLASS_WEAPON && itemClass != ITEM_CLASS_ARMOR)
                continue;
            if (Refine::GetItemRefineLevel(item) == 0)
                Refine::SetItemRefineLevel(bot, item, urand(std::min(minLevel, maxLevel), maxLevel));
            if (Affix::IsEnabled() && Affix::CanHaveAffixes(item) && Affix::GetAffixNames(item).empty())
                Affix::Roll(bot, item, "습격대");
        }
    };
}
