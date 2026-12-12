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

// Well rested: log out in an inn (or a city's rest area) and the next login gives RestBuff.Minutes of bonus
// experience (RestBuff.XpPct percent more). Settings: worldserver.conf.d/zz-restbuff.conf (RestBuff.*).

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "GameTime.h"
#include "Player.h"
#include "RestMgr.h"
#include "WorldSession.h"
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace RestBuff
{
    std::mutex Lock;
    std::unordered_set<ObjectGuid> LoggedOutRested;
    std::unordered_map<ObjectGuid, time_t> BonusUntil;

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }
}

class player_rest_buff : public PlayerScript
{
public:
    player_rest_buff() : PlayerScript("player_rest_buff") { }

    void OnLogout(Player* player) override
    {
        using namespace RestBuff;
        if (player->GetSession()->IsBot() || !sConfigMgr->GetBoolDefault("RestBuff.Enable", true, true))
            return;
        if (!player->GetRestMgr().HasRestFlag(REST_FLAG_IN_TAVERN) && !player->GetRestMgr().HasRestFlag(REST_FLAG_IN_CITY))
            return;
        std::lock_guard lk(Lock);
        LoggedOutRested.insert(player->GetGUID());
    }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        using namespace RestBuff;
        if (player->GetSession()->IsBot())
            return;
        {
            std::lock_guard lk(Lock);
            if (!LoggedOutRested.erase(player->GetGUID()))
                return;
            BonusUntil[player->GetGUID()] = GameTime::GetGameTime() + time_t(Cfg("RestBuff.Minutes", 30)) * MINUTE;
        }
        std::string text = "푹 쉬었습니다! " + std::to_string(Cfg("RestBuff.Minutes", 30)) + "분 동안 경험치 +" + std::to_string(Cfg("RestBuff.XpPct", 20)) + "%";
        player->GetSession()->SendNotification("%s", text.c_str());
        ChatHandler(player->GetSession()).SendSysMessage("|cff00ccff[휴식 효과]|r " + text);
    }

    void OnGiveXP(Player* player, uint32& amount, Unit* /*victim*/) override
    {
        using namespace RestBuff;
        if (!amount)
            return;
        bool expired = false;
        {
            std::lock_guard lk(Lock);
            auto itr = BonusUntil.find(player->GetGUID());
            if (itr == BonusUntil.end())
                return;
            if (GameTime::GetGameTime() > itr->second)
            {
                BonusUntil.erase(itr);
                expired = true;
            }
        }
        if (expired)
        {
            ChatHandler(player->GetSession()).SendSysMessage("|cff00ccff[휴식 효과]|r 휴식 효과가 끝났습니다.");
            return;
        }
        amount = amount * (100 + Cfg("RestBuff.XpPct", 20)) / 100;
    }
};

void AddSC_custom_restbuff()
{
    new player_rest_buff();
}
