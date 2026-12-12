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

// Daily bounties for a private, offline realm.
//
//  - Every period (Bounty.PeriodHours: 1 = every hour on the hour, 24 = every day at Bounty.ResetHour, server local
//    time) each character gets a few bounties: kill a number of creatures
//    of one type (beasts, undead, humanoids ...). Only creatures that are not gray to the player count; kills by the
//    player's bots count for the player.
//  - Each finished bounty pays gold, experience and refine stones; finishing all of them pays a bonus.
//  - Progress is kept in the characters database (table custom_bounty, sql/custom/characters), so a restart or a
//    logout loses nothing. The bounties are told at login and on the Refine Master's "오늘의 현상금" page.
//  - Settings: worldserver.conf.d/zz-bounty.conf (keys Bounty.*), ".reload config" applies them.

#include "ScriptMgr.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Formulas.h"
#include "GameTime.h"
#include "Group.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "Util.h"
#include "WorldSession.h"
#include "custom_bounty.h"
#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Bounty
{
    constexpr uint32 ITEM_STONE_LOW  = 9100001;   // refine stones (custom_refine.cpp)
    constexpr uint32 ITEM_STONE_MID  = 9100002;
    constexpr uint32 ITEM_STONE_HIGH = 9100003;
    constexpr uint32 MAX_BOUNTIES = 5;

    struct Task
    {
        uint32 CreatureType = 0;
        uint32 Need = 0;
        uint32 Progress = 0;
        bool Done = false;
    };

    struct State
    {
        uint32 Day = 0;
        std::vector<Task> Tasks;
        bool BonusPaid = false;
    };

    std::mutex Lock;
    std::unordered_map<ObjectGuid, State> States;   // characters online now

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }

    bool IsEnabled() { return sConfigMgr->GetBoolDefault("Bounty.Enable", true, true); }

    char const* TypeName(uint32 type)
    {
        switch (type)
        {
            case CREATURE_TYPE_BEAST:      return "야수";
            case CREATURE_TYPE_DRAGONKIN:  return "용족";
            case CREATURE_TYPE_DEMON:      return "악마";
            case CREATURE_TYPE_ELEMENTAL:  return "정령";
            case CREATURE_TYPE_GIANT:      return "거인";
            case CREATURE_TYPE_UNDEAD:     return "언데드";
            case CREATURE_TYPE_HUMANOID:   return "인간형";
            case CREATURE_TYPE_MECHANICAL: return "기계";
            default:                       return "몬스터";
        }
    }

    uint32 PeriodHours() { return std::clamp<uint32>(Cfg("Bounty.PeriodHours", 1), 1, 24); }

    // Number of the current period. Daily: year * 1000 + day of the year in server local time, the day starting at
    // Bounty.ResetHour. Shorter periods: whole periods of hours since the epoch (so they turn on the hour).
    uint32 Today()
    {
        time_t const now = GameTime::GetGameTime();
        uint32 const hours = PeriodHours();
        if (hours >= 24)
        {
            time_t const shifted = now - time_t(std::min<uint32>(Cfg("Bounty.ResetHour", 6), 23)) * HOUR;
            tm local = TimeBreakdown(shifted);
            return uint32(local.tm_year + 1900) * 1000 + uint32(local.tm_yday);
        }
        return uint32(now / (time_t(hours) * HOUR)) | 0x80000000;   // never equal to a daily number
    }

    // Minutes until the next period (shorter periods only; 0 for daily).
    uint32 MinutesLeft()
    {
        uint32 const hours = PeriodHours();
        if (hours >= 24)
            return 0;
        time_t const period = time_t(hours) * HOUR;
        time_t const now = GameTime::GetGameTime();
        return uint32((period - now % period + MINUTE - 1) / MINUTE);
    }

    char const* PeriodWord() { return PeriodHours() >= 24 ? "오늘의 현상금" : "이번 현상금"; }

    std::vector<uint32> Types()
    {
        std::vector<uint32> types;
        std::string current;
        for (char c : sConfigMgr->GetStringDefault("Bounty.Types", "1 3 4 6 7 9", true) + ",")
        {
            if (c >= '0' && c <= '9')
                current += c;
            else if (!current.empty())
            {
                types.push_back(uint32(std::stoul(current)));
                current.clear();
            }
        }
        if (types.empty())
            types = { CREATURE_TYPE_BEAST, CREATURE_TYPE_UNDEAD, CREATURE_TYPE_HUMANOID };
        return types;
    }

    State NewDay(uint32 day)
    {
        State state;
        state.Day = day;
        std::vector<uint32> types = Types();
        Trinity::Containers::RandomShuffle(types);
        uint32 count = std::clamp<uint32>(Cfg("Bounty.Count", 3), 1, MAX_BOUNTIES);
        uint32 minKills = Cfg("Bounty.KillsMin", 8);
        uint32 maxKills = std::max(minKills, Cfg("Bounty.KillsMax", 15));
        for (uint32 i = 0; i < count && i < types.size(); ++i)
            state.Tasks.push_back({ types[i], std::max<uint32>(1, urand(minKills, maxKills)), 0, false });
        return state;
    }

    void Save(ObjectGuid guid, State const& state)
    {
        uint64 const low = guid.GetCounter();
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();   // in order, all or nothing
        trans->PAppend("DELETE FROM custom_bounty WHERE guid = {}", low);
        for (std::size_t i = 0; i < state.Tasks.size(); ++i)
        {
            Task const& t = state.Tasks[i];
            trans->PAppend("INSERT INTO custom_bounty (guid, slot, day, creature_type, need, progress, done, bonus_paid) VALUES ({}, {}, {}, {}, {}, {}, {}, {})",
                low, uint32(i), state.Day, t.CreatureType, t.Need, t.Progress, t.Done ? 1 : 0, state.BonusPaid ? 1 : 0);
        }
        CharacterDatabase.CommitTransaction(trans);
    }

    State Load(ObjectGuid guid)
    {
        State state;
        if (QueryResult result = CharacterDatabase.PQuery("SELECT day, creature_type, need, progress, done, bonus_paid FROM custom_bounty WHERE guid = {} ORDER BY slot", guid.GetCounter()))
        {
            do
            {
                Field* fields = result->Fetch();
                state.Day = fields[0].GetUInt32();
                state.Tasks.push_back({ fields[1].GetUInt32(), fields[2].GetUInt32(), fields[3].GetUInt32(), fields[4].GetUInt8() != 0 });
                state.BonusPaid = fields[5].GetUInt8() != 0;
            } while (result->NextRow());
        }
        return state;
    }

    // The character's state for today, made (and saved) when the day changed. Caller holds Lock.
    State& Current(Player* player, bool* fresh = nullptr)
    {
        uint32 const today = Today();
        State& state = States[player->GetGUID()];
        if (state.Day != today || state.Tasks.empty())
        {
            state = NewDay(today);
            Save(player->GetGUID(), state);
            if (fresh)
                *fresh = true;
        }
        return state;
    }

    std::string Money(uint64 copper)
    {
        std::string text;
        if (copper >= 10000)
            text += std::to_string(copper / 10000) + "골드 ";
        text += std::to_string((copper / 100) % 100) + "실버";
        return text;
    }

    uint32 StoneFor(uint32 level)
    {
        return level >= 50 ? ITEM_STONE_HIGH : (level >= 30 ? ITEM_STONE_MID : ITEM_STONE_LOW);
    }

    std::vector<std::string> GetLines(Player* player)
    {
        std::vector<std::string> lines;
        if (!IsEnabled())
            return lines;
        std::lock_guard lk(Lock);
        State& state = Current(player);
        for (Task const& t : state.Tasks)
        {
            std::string line = std::string(TypeName(t.CreatureType)) + " 처치 " + std::to_string(std::min(t.Progress, t.Need)) + "/" + std::to_string(t.Need);
            lines.push_back(t.Done ? "|cff00ff00[완료]|r " + line : line);
        }
        uint64 gold = uint64(Cfg("Bounty.GoldPerLevel", 1000)) * player->GetLevel();
        lines.push_back("보상 (하나마다): " + Money(gold) + ", 경험치, 강화석 " + std::to_string(Cfg("Bounty.Stones", 1)) + "개");
        if (uint32 minutes = MinutesLeft())
            lines.push_back("다음 현상금까지 " + std::to_string(minutes) + "분");
        else
            lines.push_back("매일 " + std::to_string(std::min<uint32>(Cfg("Bounty.ResetHour", 6), 23)) + "시에 바뀝니다");
        return lines;
    }

    void Announce(Player* player, State const& state, bool fresh)
    {
        std::string line = std::string("|cffffd100[") + (fresh ? "새 현상금" : PeriodWord()) + "]|r ";
        for (std::size_t i = 0; i < state.Tasks.size(); ++i)
        {
            Task const& t = state.Tasks[i];
            if (i)
                line += ", ";
            line += std::string(TypeName(t.CreatureType)) + " " + std::to_string(std::min(t.Progress, t.Need)) + "/" + std::to_string(t.Need);
            if (t.Done)
                line += " (완료)";
        }
        ChatHandler(player->GetSession()).SendSysMessage(line);
    }

    void Pay(Player* player, Task const& task)
    {
        uint32 const level = player->GetLevel();
        uint64 gold = uint64(Cfg("Bounty.GoldPerLevel", 1000)) * level;
        if (gold)
            player->ModifyMoney(int64(gold));
        uint32 xp = 0;
        if (!player->IsMaxLevel())
        {
            xp = uint32(uint64(player->GetXPForNextLevel()) * Cfg("Bounty.XpPct", 10) / 100);
            if (xp)
                player->GiveXP(xp, nullptr);
        }
        uint32 stones = Cfg("Bounty.Stones", 1);
        if (stones)
            player->AddItem(StoneFor(level), stones);

        std::string line = std::string("|cffffd100[현상금 완료]|r ") + TypeName(task.CreatureType) + " " + std::to_string(task.Need) + "마리! 보상 " + Money(gold);
        if (xp)
            line += ", 경험치 " + std::to_string(xp);
        if (stones)
            line += ", 강화석 " + std::to_string(stones) + "개";
        ChatHandler(player->GetSession()).SendSysMessage(line);
        player->GetSession()->SendNotification("현상금 완료!");
        if (uint32 sound = Cfg("Bounty.Sound", 888))
            player->PlayDirectSound(sound, player);
    }

    void PayBonus(Player* player)
    {
        uint64 gold = uint64(Cfg("Bounty.AllDoneGoldPerLevel", 3000)) * player->GetLevel();
        if (gold)
            player->ModifyMoney(int64(gold));
        uint32 stones = Cfg("Bounty.AllDoneStones", 2);
        if (stones)
            player->AddItem(StoneFor(player->GetLevel()), stones);
        std::string line = std::string("|cffff8000[") + PeriodWord() + " 전부 완료]|r 추가 보상 " + Money(gold);
        if (stones)
            line += ", 강화석 " + std::to_string(stones) + "개";
        ChatHandler(player->GetSession()).SendSysMessage(line);
        player->GetSession()->SendNotification("%s 전부 완료!", PeriodWord());
    }
}

using namespace Bounty;

class player_bounty : public PlayerScript
{
public:
    player_bounty() : PlayerScript("player_bounty") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (player->GetSession()->IsBot())
            return;
        State loaded = Load(player->GetGUID());
        std::lock_guard lk(Lock);
        States[player->GetGUID()] = std::move(loaded);
        if (!IsEnabled())
            return;
        bool fresh = false;
        State& state = Current(player, &fresh);
        Announce(player, state, fresh);
    }

    void OnLogout(Player* player) override
    {
        std::lock_guard lk(Lock);
        States.erase(player->GetGUID());
    }

    void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
    {
        CharacterDatabase.PExecute("DELETE FROM custom_bounty WHERE guid = {}", guid.GetCounter());
    }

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
        if (!killer || !killed || !IsEnabled())
            return;
        if (killed->IsPet() || killed->IsSummon() || killed->IsCritter() || killed->IsTotem())
            return;

        Player* player = GetRecipient(killer, killed);
        if (!player)
            return;
        if (killed->GetLevel() <= Trinity::XP::GetGrayLevel(player->GetLevel()))
            return;   // gray creatures never count

        uint32 const type = killed->GetCreatureType();
        Task finished;
        bool paid = false, bonus = false, fresh = false;
        std::string progress;
        State announce;
        {
            std::lock_guard lk(Lock);
            State& state = Current(player, &fresh);
            for (Task& t : state.Tasks)
            {
                if (t.Done || t.CreatureType != type)
                    continue;
                ++t.Progress;
                if (t.Progress >= t.Need)
                {
                    t.Done = true;
                    finished = t;
                    paid = true;
                }
                else
                    progress = std::string("|cffffd100[현상금]|r ") + TypeName(type) + " " + std::to_string(t.Progress) + "/" + std::to_string(t.Need);
                break;
            }
            if (paid && !state.BonusPaid && std::all_of(state.Tasks.begin(), state.Tasks.end(), [](Task const& t) { return t.Done; }))
            {
                state.BonusPaid = true;
                bonus = true;
            }
            if (paid || !progress.empty())
                Save(player->GetGUID(), state);
            if (fresh)
                announce = state;
        }

        if (fresh)
            Announce(player, announce, true);   // a new period began while playing

        if (!progress.empty() && sConfigMgr->GetBoolDefault("Bounty.ShowProgress", true, true))
            ChatHandler(player->GetSession()).SendSysMessage(progress);
        if (paid)
            Pay(player, finished);
        if (bonus)
            PayBonus(player);
    }
};

void AddSC_custom_bounty()
{
    new player_bounty();
}
