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

// Kill combo: kills that follow each other within Combo.WindowSec seconds build a combo. Milestones show a big
// message in the middle of the screen with a sound, and pay bonus gold; long combos can drop refine stones.
// Kills made by your bots count for you. Settings: worldserver.conf.d/zz-combo.conf (Combo.*), ".reload config".

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "GameTime.h"
#include "Group.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include <string>
#include <unordered_map>

namespace Combo
{
    constexpr uint32 ITEM_STONE_LOW = 9100001;   // refine stones (custom_refine.cpp)
    constexpr uint32 ITEM_STONE_MID = 9100002;

    struct State
    {
        uint32 Count = 0;
        uint32 LastKillMs = 0;
    };

    std::unordered_map<ObjectGuid, State> States;

    uint32 Cfg(char const* name, int32 def)
    {
        return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true)));
    }

    // The title shown for a combo milestone, or nullptr when this count is no milestone.
    char const* MilestoneText(uint32 count)
    {
        switch (count)
        {
            case 2:  return "더블 킬!";
            case 3:  return "트리플 킬!";
            case 5:  return "5연속 처치! 멈출 수 없다!";
            case 10: return "10연속 처치! 학살자!";
            case 15: return "15연속 처치! 광전사!";
            case 20: return "20연속 처치! 전설이 되다!";
            default: return (count > 20 && count % 10 == 0) ? "신화적인 연속 처치!" : nullptr;
        }
    }

    Player* GetRecipient(Player* killer, Creature* killed)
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
}

class player_kill_combo : public PlayerScript
{
public:
    player_kill_combo() : PlayerScript("player_kill_combo") { }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        using namespace Combo;
        if (!killer || !killed || killed->GetCreatureType() == CREATURE_TYPE_CRITTER || !sConfigMgr->GetBoolDefault("Combo.Enable", true, true))
            return;

        Player* player = GetRecipient(killer, killed);
        if (!player || killed->GetLevel() + 5 < player->GetLevel())   // grey creatures do not count
            return;

        uint32 const now = GameTime::GetGameTimeMS();
        State& state = States[player->GetGUID()];
        if (state.Count && now - state.LastKillMs <= Cfg("Combo.WindowSec", 10) * IN_MILLISECONDS)
            ++state.Count;
        else
            state.Count = 1;
        state.LastKillMs = now;

        char const* title = MilestoneText(state.Count);
        if (!title)
            return;

        // big text in the middle of the screen, and a line in chat
        player->GetSession()->SendNotification("%s", title);

        uint64 gold = uint64(Cfg("Combo.GoldPerKill", 20)) * state.Count;   // copper
        if (gold)
            player->ModifyMoney(int64(gold));

        std::string line = std::string("|cffffd100[연속 처치 ") + std::to_string(state.Count) + "]|r " + title;
        if (gold)
            line += " 보너스 골드 +" + std::to_string(gold / 10000) + "골드 " + std::to_string((gold / 100) % 100) + "실버 " + std::to_string(gold % 100) + "코퍼";
        ChatHandler(player->GetSession()).SendSysMessage(line);

        player->PlayDirectSound(state.Count >= 10 ? Cfg("Combo.Sound.Big", 8960) : Cfg("Combo.Sound.Small", 888), player);

        // long combos: a chance at a refine stone
        uint32 stone = 0;
        if (state.Count >= Cfg("Combo.MidStoneFrom", 20) && urand(1, 100) <= Cfg("Combo.StoneChance", 50))
            stone = ITEM_STONE_MID;
        else if (state.Count >= Cfg("Combo.LowStoneFrom", 10) && urand(1, 100) <= Cfg("Combo.StoneChance", 50))
            stone = ITEM_STONE_LOW;
        if (stone && player->AddItem(stone, 1))
            ChatHandler(player->GetSession()).SendSysMessage(stone == ITEM_STONE_MID ? "|cff0070dd연속 처치 보상: 상급 강화석!|r" : "|cff1eff00연속 처치 보상: 하급 강화석!|r");
    }

    void OnLogout(Player* player) override
    {
        Combo::States.erase(player->GetGUID());
    }
};

void AddSC_custom_combo()
{
    new player_kill_combo();
}
