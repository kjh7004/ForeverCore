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

// Raid squads (습격대, Playerbot.World.Squad.*): on a PvP realm, now and then two or three world bots of the enemy faction, of any
// level and in refined gear, come for a real player. They walk up to him, laugh and point at him, and sometimes (AttackPct, one roll a
// minute while they are near) fall on him; after a while they go home (log out).
//
// The world thread (WorldBotSpawner::DriveSquads) logs them in, decides each squad's mood and publishes every member's view here once a
// second; the idle rule idle:raid_squad (Bot/States/Rules/AmbientRules.cpp) reads it on the bot's own thread and moves, taunts or attacks.
#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Playerbot::V2::Squads
{
struct Link
{
    std::uint64_t target = 0;   // guid counter of the player the squad came for
    std::uint32_t map = 0;      // the target's map and position, a second old at most
    float x = 0.f, y = 0.f, z = 0.f;
    bool attack = false;        // this minute's mood: fall on him (true) or only mock him
    std::uint8_t slot = 0;      // place around the target (0..)
    bool raid = false;          // a town raid (공격대): x/y/z is the town, no target player; fight anything hostile there
};

// A town under a raid: the free world bots of the defending side near it go to help (idle:town_defense).
struct Defense
{
    std::uint32_t map = 0;
    float x = 0.f, y = 0.f, z = 0.f;
    bool alliance = true;       // the side that defends
    float radius = 800.f;       // bots this close come
    std::uint8_t min_level = 1;
};

class DefenseBoard
{
public:
    static DefenseBoard& Get()
    {
        static DefenseBoard b;
        return b;
    }
    void Publish(std::vector<Defense> d)
    {
        auto next = std::make_shared<std::vector<Defense> const>(std::move(d));
        std::lock_guard<std::mutex> g(mtx_);
        cur_ = std::move(next);
    }
    std::shared_ptr<std::vector<Defense> const> Current() const
    {
        std::lock_guard<std::mutex> g(mtx_);
        return cur_;
    }

private:
    mutable std::mutex mtx_;
    std::shared_ptr<std::vector<Defense> const> cur_ = std::make_shared<std::vector<Defense> const>();
};

class Board
{
public:
    static Board& Get()
    {
        static Board b;
        return b;
    }
    void Publish(std::unordered_map<std::uint64_t, Link> links)
    {
        auto next = std::make_shared<std::unordered_map<std::uint64_t, Link> const>(std::move(links));
        std::lock_guard<std::mutex> g(mtx_);
        cur_ = std::move(next);
    }
    std::shared_ptr<std::unordered_map<std::uint64_t, Link> const> Current() const
    {
        std::lock_guard<std::mutex> g(mtx_);
        return cur_;
    }
    bool Has(std::uint64_t bot) const
    {
        auto keep = Current();
        return keep && keep->contains(bot);
    }

private:
    mutable std::mutex mtx_;
    std::shared_ptr<std::unordered_map<std::uint64_t, Link> const> cur_ = std::make_shared<std::unordered_map<std::uint64_t, Link> const>();
};

} // namespace Playerbot::V2::Squads
