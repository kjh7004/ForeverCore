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

#ifndef CUSTOM_REFINE_H
#define CUSTOM_REFINE_H

#include "Define.h"

class Item;
class Player;

// The refine level of an item (custom_refine.cpp), for other custom systems such as dropped pre-refined gear.
namespace Refine
{
    uint32 GetItemRefineLevel(Item const* item);
    // Sets the level with the colour and glow of zz-refine.conf; clamps to Refine.MaxLevel.
    void SetItemRefineLevel(Player* player, Item* item, uint32 level);
}

#endif
