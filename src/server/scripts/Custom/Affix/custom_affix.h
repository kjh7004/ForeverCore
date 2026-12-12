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

#ifndef CUSTOM_AFFIX_H
#define CUSTOM_AFFIX_H

#include "Define.h"
#include <string>
#include <vector>

class Item;
class Player;

// Random options (affixes) on rare+ weapons and armor; see custom_affix.cpp. Used by the Refine Master's reroll.
namespace Affix
{
    bool IsEnabled();
    bool CanHaveAffixes(Item const* item);
    // The affixes now on the item, as the tooltip shows them ("적중 시 발동: 전격 (10%)", "+8 힘").
    std::vector<std::string> GetAffixNames(Item const* item);
    // Rolls new affixes onto the item (equipped or not) and tells the player under 'header'. Returns true when one of
    // them is legendary.
    bool Roll(Player* player, Item* item, char const* header);
    bool Reroll(Player* player, Item* item);
    bool IsRerollEnabled();
    uint64 GetRerollCost(Item const* item);
}

#endif
