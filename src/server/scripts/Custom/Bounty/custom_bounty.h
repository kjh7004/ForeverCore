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

#ifndef CUSTOM_BOUNTY_H
#define CUSTOM_BOUNTY_H

#include <string>
#include <vector>

class Player;

// Daily bounties (custom_bounty.cpp), shown by the Refine Master too.
namespace Bounty
{
    bool IsEnabled();
    // One line per bounty of today ("언데드 처치 4/12", done ones marked), plus the reward line.
    std::vector<std::string> GetLines(Player* player);
}

#endif
