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

// Extra weapon and armor kinds per class for a private realm (zz-proficiency.conf):
//   Custom.Proficiency.Rogue = "mail 2hsword 2haxe ..."
// At every login (and ".reload config" + relog) a real player of that class gets the weapon skill at its level's maximum and the
// proficiency, so the items can be equipped. Armor kinds outside the class's own (ChrClasses ArmorTypeMask) are accepted by
// Player::CanUseItem when the player has the armor proficiency (core change). The client may still draw such items in red.

#include "ScriptMgr.h"
#include "Config.h"
#include "ItemTemplate.h"
#include "Player.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include <cctype>
#include <sstream>
#include <string>

namespace
{
    struct Kind { char const* Name; ItemClass Class; uint32 SubClass; uint32 Skill; };

    Kind const Kinds[] =
    {
        { "axe",      ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_AXE,      44 },
        { "2haxe",    ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_AXE2,     172 },
        { "bow",      ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_BOW,      45 },
        { "gun",      ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_GUN,      46 },
        { "mace",     ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_MACE,     54 },
        { "2hmace",   ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_MACE2,    160 },
        { "polearm",  ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_POLEARM,  229 },
        { "sword",    ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_SWORD,    43 },
        { "2hsword",  ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_SWORD2,   55 },
        { "staff",    ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_STAFF,    136 },
        { "fist",     ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_FIST_WEAPON, 473 },
        { "dagger",   ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_DAGGER,   173 },
        { "thrown",   ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_THROWN,   176 },
        { "crossbow", ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_CROSSBOW, 226 },
        { "wand",     ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_WAND,     228 },
        { "cloth",    ITEM_CLASS_ARMOR,  ITEM_SUBCLASS_ARMOR_CLOTH,     415 },
        { "leather",  ITEM_CLASS_ARMOR,  ITEM_SUBCLASS_ARMOR_LEATHER,   414 },
        { "mail",     ITEM_CLASS_ARMOR,  ITEM_SUBCLASS_ARMOR_MAIL,      413 },
        { "plate",    ITEM_CLASS_ARMOR,  ITEM_SUBCLASS_ARMOR_PLATE,     293 },
        { "shield",   ITEM_CLASS_ARMOR,  ITEM_SUBCLASS_ARMOR_SHIELD,    433 },
    };

    char const* ClassKey(uint8 cls)
    {
        switch (cls)
        {
            case CLASS_WARRIOR: return "Warrior";
            case CLASS_PALADIN: return "Paladin";
            case CLASS_HUNTER:  return "Hunter";
            case CLASS_ROGUE:   return "Rogue";
            case CLASS_PRIEST:  return "Priest";
            case CLASS_SHAMAN:  return "Shaman";
            case CLASS_MAGE:    return "Mage";
            case CLASS_WARLOCK: return "Warlock";
            case CLASS_DRUID:   return "Druid";
            default:            return nullptr;
        }
    }
}

class player_custom_proficiency : public PlayerScript
{
public:
    player_custom_proficiency() : PlayerScript("player_custom_proficiency") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!player || player->GetSession()->IsBot() || !sConfigMgr->GetBoolDefault("Custom.Proficiency.Enable", true, true))
            return;
        char const* key = ClassKey(player->GetClass());
        if (!key)
            return;
        std::string list = sConfigMgr->GetStringDefault(std::string("Custom.Proficiency.") + key, "", true);
        for (char& c : list)
            c = (c == ',' || c == ';') ? ' ' : char(std::tolower(static_cast<unsigned char>(c)));

        bool weapons = false, armor = false;
        std::istringstream words(list);
        std::string word;
        while (words >> word)
        {
            // titangrip: a two-handed axe, mace or sword in each hand (the class must be able to dual wield)
            if (word == "titangrip")
            {
                player->SetCanTitanGrip(true, 0, ITEM_CLASS_WEAPON,
                    (1 << ITEM_SUBCLASS_WEAPON_AXE2) | (1 << ITEM_SUBCLASS_WEAPON_MACE2) | (1 << ITEM_SUBCLASS_WEAPON_SWORD2));
                continue;
            }
            for (Kind const& kind : Kinds)
            {
                if (word != kind.Name)
                    continue;
                uint16 const max = player->GetMaxSkillValueForLevel();
                if (kind.Class == ITEM_CLASS_WEAPON)
                {
                    if (player->GetPureSkillValue(kind.Skill) < max)
                        player->SetSkill(kind.Skill, 0, max, max);
                    player->AddWeaponProficiency(1 << kind.SubClass);
                    weapons = true;
                }
                else
                {
                    if (!player->HasSkill(kind.Skill))
                        player->SetSkill(kind.Skill, 0, 1, 1);
                    player->AddArmorProficiency(1 << kind.SubClass);
                    armor = true;
                }
            }
        }
        if (weapons)
            player->SendProficiency(ITEM_CLASS_WEAPON, player->GetWeaponProficiency());
        if (armor)
            player->SendProficiency(ITEM_CLASS_ARMOR, player->GetArmorProficiency());
    }
};

void AddSC_custom_proficiency()
{
    new player_custom_proficiency();
}
