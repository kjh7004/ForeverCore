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

// HitFeel: tells the HitFeel add-on of every hit the player (or the player's pet) lands, so it can play its own hit and
// critical hit sounds. This client forbids add-ons the combat log, so the server sends a hidden add-on whisper
// (prefix "HITFEEL") to the player instead: "<kind><result>", kind M = melee or ranged swing, S = spell, P = pet;
// result H = hit, C = critical. With HitFeel.SystemLine = 1 it is sent as a system line starting "HF~", which the
// add-on hides (for a client that never raises CHAT_MSG_ADDON for self whispers).
// Hook: g_HitFeelHook in Unit.cpp (SendAttackStateUpdate, SendSpellNonMeleeDamageLog).

#include "ScriptMgr.h"
#include "ChatPackets.h"
#include "Config.h"
#include "Player.h"
#include "SharedDefines.h"
#include "Unit.h"
#include "WorldSession.h"
#include <string>

namespace HitFeel
{
    constexpr char const* PREFIX = "HITFEEL";
    constexpr char const* SYSTEM_MARKER = "HF~";

    void Send(Player* player, std::string const& body)
    {
        WorldSession* session = player->GetSession();
        if (!session || session->IsBot())
            return;

        if (sConfigMgr->GetBoolDefault("HitFeel.SystemLine", false, true))
        {
            WorldPackets::Chat::Chat line;
            line.Initialize(CHAT_MSG_SYSTEM, LANG_UNIVERSAL, nullptr, nullptr, std::string(SYSTEM_MARKER) + body);
            session->SendPacket(line.Write());
            return;
        }

        // sender == receiver: the client hands a self-addressed addon whisper straight to CHAT_MSG_ADDON.
        WorldPackets::Chat::Chat packet;
        packet.Initialize(CHAT_MSG_WHISPER, LANG_ADDON, player, player, body, 0, "", DEFAULT_LOCALE, PREFIX);
        session->SendPacket(packet.Write());
    }

    void OnHit(Unit* attacker, Unit* /*victim*/, bool critical, bool spell)
    {
        if (!attacker || !sConfigMgr->GetBoolDefault("HitFeel.Enable", true, true))
            return;

        char kind = spell ? 'S' : 'M';
        Player* player = attacker->ToPlayer();
        if (!player)
        {
            // a pet or guardian of a player
            if (!attacker->IsPet() && !attacker->IsGuardian())
                return;
            player = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
            if (!player)
                return;
            kind = 'P';
        }

        Send(player, std::string(1, kind) + (critical ? 'C' : 'H'));
    }
}

class world_hitfeel : public WorldScript
{
public:
    world_hitfeel() : WorldScript("world_hitfeel") { }

    void OnStartup() override
    {
        g_HitFeelHook = &HitFeel::OnHit;
    }

    void OnShutdown() override
    {
        g_HitFeelHook = nullptr;
    }
};

void AddSC_custom_hitfeel()
{
    new world_hitfeel();
    g_HitFeelHook = &HitFeel::OnHit;
}
