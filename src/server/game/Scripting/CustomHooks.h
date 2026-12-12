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

#ifndef TRINITY_CUSTOM_HOOKS_H
#define TRINITY_CUSTOM_HOOKS_H

// Calls between the custom scripts (scripts/Custom) and the bot module (modules/PlayerbotV2), which do not link each other: the side that
// has the code sets the function at startup, the other calls it when it is set. World thread only.

#include "Define.h"
#include <functional>

class Player;

namespace CustomHooks
{
    // Refine every equipped weapon and armor piece of a bot to a random level in [minLevel, maxLevel] and give it random options
    // (set by scripts/Custom/Refine, called by the bot module for raid squads).
    inline std::function<void(Player* bot, uint32 minLevel, uint32 maxLevel)> GearUpRaider;
}

#endif
