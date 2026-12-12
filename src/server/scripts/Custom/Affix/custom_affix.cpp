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

// Random options (affixes) for a private, offline realm.
//
//  - A rare (blue) or better weapon or armor piece that a player loots gets random options: weapons a chance-on-hit
//    spell, armor a stat or a resistance. Usually one, sometimes two. Each roll has a tier: common, rare or legendary
//    (legendary weapon procs are the famous ones: Thunderfury's lightning, Sulfuras' fireball ...). Armor tiers scale
//    the number. Weapon procs depend on the weapon type (staves cast spells, two-handers stun or shred armor ...).
//  - The options are SpellItemEnchantment rows (9171000+, hotfix SQL made by contrib/affix/gen_affix.py) put in the
//    item's random property enchant slots 0 and 1, so a real enchant (permanent slot), oils and poisons (temporary
//    slot) and the refine glow (illusion modifier) all stay.
//  - Looted gear may also come pre-refined (+1 .. +10), through custom_refine.cpp.
//  - The Refine Master (custom_refine.cpp) rerolls the options for gold.
//  - Bots get options at their own chances (Affix.Bot.*, 0 = never). Settings: worldserver.conf.d/zz-affix.conf (keys Affix.*), ".reload config" applies them.

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "DB2Stores.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include "custom_affix.h"
#include "custom_affix_data.h"
#include "../Refine/custom_refine.h"
#include <algorithm>
#include <cstdio>
#include <shared_mutex>
#include <string>
#include <vector>

namespace Affix
{
    constexpr EnchantmentSlot AFFIX_SLOTS[] = { PROP_ENCHANTMENT_SLOT_0, PROP_ENCHANTMENT_SLOT_1 };
    constexpr uint32 MAX_AFFIXES = 2;

    constexpr uint8 TIER_COMMON = 1;
    constexpr uint8 TIER_RARE = 2;
    constexpr uint8 TIER_LEGENDARY = 3;

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }

    std::vector<uint32> Numbers(char const* name, char const* def)
    {
        std::vector<uint32> numbers;
        std::string current;
        for (char c : sConfigMgr->GetStringDefault(name, def, true) + ",")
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

    // Index picked by weight; weights may be any size, an empty or all-zero list gives 0.
    std::size_t PickWeighted(std::vector<uint32> const& weights)
    {
        uint64 total = 0;
        for (uint32 w : weights)
            total += w;
        if (!total)
            return 0;
        uint64 roll = urand(1, uint32(std::min<uint64>(total, 0xFFFFFFFF)));
        for (std::size_t i = 0; i < weights.size(); ++i)
        {
            if (roll <= weights[i])
                return i;
            roll -= weights[i];
        }
        return weights.size() - 1;
    }

    bool IsOurEnchant(uint32 enchantId) { return enchantId >= ENCHANT_FIRST && enchantId <= ENCHANT_LAST; }

    bool IsEnabled() { return sConfigMgr->GetBoolDefault("Affix.Enable", true, true); }
    bool IsRerollEnabled() { return IsEnabled() && sConfigMgr->GetBoolDefault("Affix.Reroll.Enable", true, true); }

    bool CanHaveAffixes(Item const* item)
    {
        ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
        if (!proto || proto->GetQuality() < Cfg("Affix.MinQuality", ITEM_QUALITY_RARE))
            return false;
        if (proto->GetClass() == ITEM_CLASS_WEAPON)
            return proto->GetSubClass() != ITEM_SUBCLASS_WEAPON_FISHING_POLE && proto->GetSubClass() != ITEM_SUBCLASS_WEAPON_MISCELLANEOUS;
        if (proto->GetClass() != ITEM_CLASS_ARMOR)
            return false;
        InventoryType invType = proto->GetInventoryType();
        return invType != INVTYPE_NON_EQUIP && invType != INVTYPE_BODY && invType != INVTYPE_TABARD;
    }

    uint64 GetRerollCost(Item const* item)
    {
        return uint64(Cfg("Affix.Reroll.CostPerItemLevel", 1000)) * std::max<uint32>(1, item->GetTemplate()->GetBaseItemLevel());
    }

    bool MatchesGroup(WeaponGroup group, uint32 subclass)
    {
        bool const oneHand = subclass == ITEM_SUBCLASS_WEAPON_AXE || subclass == ITEM_SUBCLASS_WEAPON_MACE || subclass == ITEM_SUBCLASS_WEAPON_SWORD
            || subclass == ITEM_SUBCLASS_WEAPON_FIST_WEAPON || subclass == ITEM_SUBCLASS_WEAPON_DAGGER || subclass == ITEM_SUBCLASS_WEAPON_WARGLAIVES
            || subclass == ITEM_SUBCLASS_WEAPON_EXOTIC;
        bool const twoHand = subclass == ITEM_SUBCLASS_WEAPON_AXE2 || subclass == ITEM_SUBCLASS_WEAPON_MACE2 || subclass == ITEM_SUBCLASS_WEAPON_SWORD2
            || subclass == ITEM_SUBCLASS_WEAPON_POLEARM || subclass == ITEM_SUBCLASS_WEAPON_SPEAR || subclass == ITEM_SUBCLASS_WEAPON_EXOTIC2;
        bool const staff = subclass == ITEM_SUBCLASS_WEAPON_STAFF || subclass == ITEM_SUBCLASS_WEAPON_WAND;
        bool const ranged = subclass == ITEM_SUBCLASS_WEAPON_BOW || subclass == ITEM_SUBCLASS_WEAPON_GUN || subclass == ITEM_SUBCLASS_WEAPON_CROSSBOW
            || subclass == ITEM_SUBCLASS_WEAPON_THROWN;

        switch (group)
        {
            case GROUP_ALL:    return true;
            case GROUP_MELEE:  return oneHand || twoHand || subclass == ITEM_SUBCLASS_WEAPON_STAFF;
            case GROUP_1H:     return oneHand;
            case GROUP_2H:     return twoHand;
            case GROUP_DAGGER: return subclass == ITEM_SUBCLASS_WEAPON_DAGGER;
            case GROUP_STAFF:  return staff;
            case GROUP_RANGED: return ranged;
            case GROUP_MACE:   return subclass == ITEM_SUBCLASS_WEAPON_MACE || subclass == ITEM_SUBCLASS_WEAPON_MACE2;
            case GROUP_MACE2H: return subclass == ITEM_SUBCLASS_WEAPON_MACE2;
            default:           return false;
        }
    }

    uint8 RollTier()
    {
        std::vector<uint32> weights = Numbers("Affix.TierWeights", "80 18 2");
        weights.resize(3, 0);
        return uint8(PickWeighted(weights) + 1);
    }

    // Value of a stat or resistance roll: the base range (at item level 60) scaled by the item level and the tier.
    uint32 ScaledValue(RangeAffix const& range, uint32 itemLevel, uint8 tier, uint32 maxValue)
    {
        uint32 value = urand(range.Min, range.Max);
        uint32 levelPct = std::clamp<uint32>(itemLevel * 100 / 60, Cfg("Affix.Armor.MinLevelScalePct", 25), 150);
        uint32 tierPct = tier == TIER_LEGENDARY ? Cfg("Affix.Armor.LegendaryPct", 200) : (tier == TIER_RARE ? Cfg("Affix.Armor.RarePct", 150) : 100);
        value = value * levelPct / 100 * tierPct / 100;
        return std::clamp<uint32>(value, 1, maxValue);
    }

    struct Rolled { uint32 EnchantId; uint8 Tier; };

    std::vector<Rolled> RollFor(Item const* item)
    {
        std::vector<Rolled> rolled;
        ItemTemplate const* proto = item->GetTemplate();
        uint32 count = 1;
        if (urand(1, 100) <= Cfg("Affix.SecondChancePct", 10))
            count = MAX_AFFIXES;

        if (proto->GetClass() == ITEM_CLASS_WEAPON)
        {
            for (uint32 n = 0; n < count; ++n)
            {
                uint8 tier = RollTier();
                // the best tier the weapon type has at or below the rolled one
                for (; tier >= TIER_COMMON; --tier)
                {
                    std::vector<ProcAffix const*> candidates;
                    for (ProcAffix const& proc : Procs)
                        if (proc.Tier == tier && MatchesGroup(proc.Group, proto->GetSubClass())
                            && std::none_of(rolled.begin(), rolled.end(), [&](Rolled const& r) { return r.EnchantId == proc.EnchantId; }))
                            candidates.push_back(&proc);
                    if (!candidates.empty())
                    {
                        rolled.push_back({ Trinity::Containers::SelectRandomContainerElement(candidates)->EnchantId, tier });
                        break;
                    }
                }
            }
            return rolled;
        }

        uint32 const itemLevel = proto->GetBaseItemLevel();
        std::vector<uint32> used;   // stat types and schools already rolled (stat t, resistance 100 + school)
        for (uint32 n = 0; n < count; ++n)
        {
            uint8 tier = RollTier();
            bool const resistance = urand(1, 100) <= Cfg("Affix.Armor.ResistancePct", 30);
            if (resistance)
            {
                std::vector<RangeAffix const*> candidates;
                for (RangeAffix const& r : Resistances)
                    if (std::find(used.begin(), used.end(), 100 + r.Arg) == used.end())
                        candidates.push_back(&r);
                if (candidates.empty())
                    continue;
                RangeAffix const* pick = Trinity::Containers::SelectRandomContainerElement(candidates);
                used.push_back(100 + pick->Arg);
                rolled.push_back({ RES_ENCHANT_BASE + pick->Arg * 100 + ScaledValue(*pick, itemLevel, tier, RES_MAX), tier });
            }
            else
            {
                std::vector<RangeAffix const*> candidates;
                for (RangeAffix const& r : Stats)
                    if (std::find(used.begin(), used.end(), r.Arg) == used.end())
                        candidates.push_back(&r);
                if (candidates.empty())
                    continue;
                RangeAffix const* pick = Trinity::Containers::SelectRandomContainerElement(candidates);
                used.push_back(pick->Arg);
                rolled.push_back({ STAT_ENCHANT_BASE + pick->Arg * 100 + ScaledValue(*pick, itemLevel, tier, STAT_MAX), tier });
            }
        }
        return rolled;
    }

    std::string Describe(uint32 enchantId)
    {
        for (ProcAffix const& proc : Procs)
            if (proc.EnchantId == enchantId)
                return std::string("적중 시 발동: ") + proc.Name + " (" + std::to_string(proc.Chance) + "%)";

        static char const* const statNames[] = { "", "", "", "민첩성", "힘", "지능", "정신력", "체력" };
        static char const* const schoolNames[] = { "", "신성 저항", "화염 저항", "자연 저항", "냉기 저항", "암흑 저항", "비전 저항" };
        if (enchantId > STAT_ENCHANT_BASE && enchantId < RES_ENCHANT_BASE)
        {
            uint32 stat = (enchantId - STAT_ENCHANT_BASE) / 100;
            uint32 value = (enchantId - STAT_ENCHANT_BASE) % 100;
            if (stat < std::size(statNames))
                return "+" + std::to_string(value) + " " + statNames[stat];
        }
        if (enchantId > RES_ENCHANT_BASE && enchantId <= ENCHANT_LAST)
        {
            uint32 school = (enchantId - RES_ENCHANT_BASE) / 100;
            uint32 value = (enchantId - RES_ENCHANT_BASE) % 100;
            if (school < std::size(schoolNames))
                return "+" + std::to_string(value) + " " + schoolNames[school];
        }
        return "알 수 없는 옵션 " + std::to_string(enchantId);
    }

    char const* TierColor(uint8 tier)
    {
        switch (tier)
        {
            case TIER_LEGENDARY: return "|cffff8000";
            case TIER_RARE:      return "|cff0070dd";
            default:             return "|cff1eff00";
        }
    }

    std::vector<std::string> GetAffixNames(Item const* item)
    {
        std::vector<std::string> names;
        for (EnchantmentSlot slot : AFFIX_SLOTS)
            if (uint32 enchantId = item->GetEnchantmentId(slot); IsOurEnchant(enchantId))
                names.push_back(Describe(enchantId));
        return names;
    }

    // Puts the rolled options on the item; a slot not rolled is cleared. Equipped gear is re-applied around the change.
    void SetAffixes(Player* player, Item* item, std::vector<Rolled> const& rolled)
    {
        bool const equipped = item->IsEquipped();
        for (std::size_t i = 0; i < std::size(AFFIX_SLOTS); ++i)
        {
            EnchantmentSlot slot = AFFIX_SLOTS[i];
            uint32 oldId = item->GetEnchantmentId(slot);
            if (oldId && !IsOurEnchant(oldId))
                continue;   // a real random property: leave it alone
            uint32 newId = i < rolled.size() ? rolled[i].EnchantId : 0;
            if (!sSpellItemEnchantmentStore.LookupEntry(newId))
                newId = 0;   // the hotfix SQL is missing: never put an unknown enchantment on an item
            if (oldId == newId)
                continue;
            if (equipped)
                player->ApplyEnchantment(item, slot, false);
            item->SetEnchantment(slot, newId, 0, 0);
            if (equipped)
                player->ApplyEnchantment(item, slot, true);
        }
        item->SetState(ITEM_CHANGED, player);
    }

    void Tell(Player* player, Item* item, std::vector<Rolled> const& rolled, char const* header)
    {
        if (rolled.empty())
            return;
        std::string line = std::string("|cffffd100[") + header + "]|r " + item->GetTemplate()->GetName(player->GetSession()->GetSessionDbLocaleIndex()) + ": ";
        for (std::size_t i = 0; i < rolled.size(); ++i)
        {
            if (i)
                line += ", ";
            line += std::string(TierColor(rolled[i].Tier)) + Describe(rolled[i].EnchantId) + "|r";
        }
        ChatHandler(player->GetSession()).SendSysMessage(line);
    }

    bool HasLegendary(std::vector<Rolled> const& rolled)
    {
        return std::any_of(rolled.begin(), rolled.end(), [](Rolled const& r) { return r.Tier == TIER_LEGENDARY; });
    }


    // A bot found gear with options (or refined): real players hear of it, as Affix.Bot.Announce says
    // (0 = nobody, 1 = the real players in the bot's group, 2 = every real player online).
    void TellAboutBot(Player* bot, Item* item, std::vector<Rolled> const& rolled, uint32 refineLevel)
    {
        uint32 const mode = Cfg("Affix.Bot.Announce", 2);
        if (!mode || (rolled.empty() && !refineLevel))
            return;
        std::vector<Player*> listeners;
        if (mode == 1)
        {
            if (Group* group = bot->GetGroup())
                for (GroupReference const& ref : group->GetMembers())
                    if (Player* member = ref.GetSource(); member && member->IsInWorld() && !member->GetSession()->IsBot())
                        listeners.push_back(member);
        }
        else
        {
            std::shared_lock lock(*HashMapHolder<Player>::GetLock());
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
                if (player && player->IsInWorld() && !player->GetSession()->IsBot())
                    listeners.push_back(player);
        }
        ItemTemplate const* proto = item->GetTemplate();
        char color[16];
        snprintf(color, sizeof(color), "|c%08x", ItemQualityColors[std::min<uint32>(proto->GetQuality(), MAX_ITEM_QUALITY - 1)]);
        for (Player* listener : listeners)
        {
            std::string line = std::string("|cff80c0ff[봇 ") + bot->GetName() + "]|r " + color + "[";
            if (refineLevel)
                line += "+" + std::to_string(refineLevel) + " ";
            line += std::string(proto->GetName(listener->GetSession()->GetSessionDbLocaleIndex())) + "]|r";
            for (std::size_t i = 0; i < rolled.size(); ++i)
                line += std::string(i ? ", " : " 획득: ") + TierColor(rolled[i].Tier) + Describe(rolled[i].EnchantId) + "|r";
            if (rolled.empty())
                line += " 획득!";
            if (HasLegendary(rolled))
                line += " |cffff8000(전설!)|r";
            ChatHandler(listener->GetSession()).SendSysMessage(line);
        }
    }

    bool Roll(Player* player, Item* item, char const* header)
    {
        std::vector<Rolled> rolled = RollFor(item);
        SetAffixes(player, item, rolled);
        Tell(player, item, rolled, header);
        return HasLegendary(rolled);
    }

    bool Reroll(Player* player, Item* item)
    {
        return Roll(player, item, "새 랜덤 옵션");
    }
}

using namespace Affix;

class player_affix_loot : public PlayerScript
{
public:
    player_affix_loot() : PlayerScript("player_affix_loot") { }

    void OnLootItem(Player* player, Item* item) override
    {
        if (!player || !item || !IsEnabled() || !CanHaveAffixes(item))
            return;
        // bots get options too, at their own (lower) chances; real players hear of it (Affix.Bot.Announce)
        bool const bot = player->GetSession()->IsBot();
        uint32 refined = 0;
        for (EnchantmentSlot slot : AFFIX_SLOTS)
            if (item->GetEnchantmentId(slot))
                return;   // already has options or a real random property

        // dropped already refined
        if (Refine::GetItemRefineLevel(item) == 0 && urand(1, 100) <= (bot ? Cfg("Affix.Bot.RefineChancePct", 3) : Cfg("Affix.Drop.RefineChancePct", 15)))
        {
            std::vector<uint32> weights = Numbers("Affix.Drop.RefineWeights", "30 22 16 11 8 5 4 2 1 1");
            weights.resize(std::min<std::size_t>(weights.size(), 10));
            if (!weights.empty())
            {
                uint32 level = uint32(PickWeighted(weights) + 1);
                Refine::SetItemRefineLevel(player, item, level);
                refined = level;
                if (!bot)
                    ChatHandler(player->GetSession()).PSendSysMessage("|cffffd100[강화된 장비]|r %s 이(가) +%u 강화된 채로 나왔습니다!",
                    item->GetTemplate()->GetName(player->GetSession()->GetSessionDbLocaleIndex()), level);
            }
        }

        if (urand(1, 100) > (bot ? Cfg("Affix.Bot.ChancePct", 10) : Cfg("Affix.ChancePct", 100)))
        {
            if (bot && refined)
                TellAboutBot(player, item, {}, refined);
            return;
        }

        std::vector<Rolled> rolled = RollFor(item);
        SetAffixes(player, item, rolled);
        if (bot)
        {
            TellAboutBot(player, item, rolled, refined);
            return;
        }
        Tell(player, item, rolled, "랜덤 옵션");
        if (HasLegendary(rolled))
        {
            player->GetSession()->SendNotification("전설 옵션 획득!");
            if (uint32 sound = Cfg("Affix.LegendarySound", 8960))
                player->PlayDirectSound(sound, player);
        }
    }
};

void AddSC_custom_affix()
{
    new player_affix_loot();
}
