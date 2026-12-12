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

// Collection books (도감) for a private, offline realm.
//
//  - Monster book: a creature kind (entry) is registered once the player (or the player's bot) has killed it
//    Codex.Monster.KillsToRegister times.
//  - Item book: a weapon or armor piece (entry) of Codex.Item.MinQuality or better is registered when it is looted,
//    and at login for everything the character carries.
//  - Every Codex.*.Step registrations of a book give Codex.*.StatsPerStep to all five base stats, for good: the bonus
//    is a flat stat modifier, put back at every login.
//  - Kept per character in the characters database (table custom_codex). Shown by the Refine Master ("도감 보기").
//  - The ForeverCodex add-on draws both books: the server sends it the books as hidden add-on whispers (prefix FCODEX) at
//    login, when the add-on asks (FCODEX "SYNC") and at every kill or registration (see Net below).
//  - Settings: worldserver.conf.d/zz-codex.conf (keys Codex.*), ".reload config" applies them (the stat bonus follows
//    at the next registration or login).

#include "ScriptMgr.h"
#include "Bag.h"
#include "Chat.h"
#include "ChatPackets.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "WorldSession.h"
#include "custom_codex.h"
#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Codex
{
    enum Book : uint8
    {
        BOOK_MONSTER = 0,
        BOOK_ITEM    = 1,
        MAX_BOOKS
    };

    struct Entry { uint32 Progress = 0; bool Registered = false; };

    struct State
    {
        std::unordered_map<uint32, Entry> Books[MAX_BOOKS];
        uint32 Registered[MAX_BOOKS] = { 0, 0 };
        int32 AppliedBonus = 0;   // stat points now added to each base stat
        std::string LastName[MAX_BOOKS];
    };

    std::mutex Lock;
    std::unordered_map<ObjectGuid, State> States;   // characters online now

    uint32 Cfg(char const* name, int32 def) { return uint32(std::max(0, sConfigMgr->GetIntDefault(name, def, true))); }

    bool IsEnabled() { return sConfigMgr->GetBoolDefault("Codex.Enable", true, true); }

    char const* BookName(uint8 book) { return book == BOOK_MONSTER ? "몬스터 도감" : "아이템 도감"; }
    uint32 Step(uint8 book) { return std::max<uint32>(1, Cfg(book == BOOK_MONSTER ? "Codex.Monster.Step" : "Codex.Item.Step", 10)); }
    uint32 PerStep(uint8 book) { return Cfg(book == BOOK_MONSTER ? "Codex.Monster.StatsPerStep" : "Codex.Item.StatsPerStep", 1); }

    int32 BonusFor(State const& state)
    {
        uint64 bonus = 0;
        for (uint8 book = 0; book < MAX_BOOKS; ++book)
            bonus += uint64(state.Registered[book] / Step(book)) * PerStep(book);
        if (uint32 cap = Cfg("Codex.MaxBonus", 0))
            bonus = std::min<uint64>(bonus, cap);
        return int32(std::min<uint64>(bonus, 10000));
    }

    // Brings the player's stat bonus to what the books are worth now. Caller holds Lock.
    void ApplyBonus(Player* player, State& state)
    {
        int32 const target = IsEnabled() ? BonusFor(state) : 0;
        int32 const delta = target - state.AppliedBonus;
        if (!delta)
            return;
        for (uint8 stat = STAT_STRENGTH; stat < MAX_STATS; ++stat)
            player->HandleStatFlatModifier(UnitMods(UNIT_MOD_STAT_START + stat), TOTAL_VALUE, float(std::abs(delta)), delta > 0);
        state.AppliedBonus = target;
    }

    void SaveEntry(Player* player, uint8 book, uint32 entry, Entry const& e)
    {
        CharacterDatabase.PExecute("REPLACE INTO custom_codex (guid, book, entry, progress, registered) VALUES ({}, {}, {}, {}, {})",
            player->GetGUID().GetCounter(), uint32(book), entry, e.Progress, e.Registered ? 1 : 0);
    }

    State Load(ObjectGuid guid)
    {
        State state;
        if (QueryResult result = CharacterDatabase.PQuery("SELECT book, entry, progress, registered FROM custom_codex WHERE guid = {}", guid.GetCounter()))
        {
            do
            {
                Field* fields = result->Fetch();
                uint8 book = fields[0].GetUInt8();
                if (book >= MAX_BOOKS)
                    continue;
                Entry e{ fields[2].GetUInt32(), fields[3].GetUInt8() != 0 };
                state.Books[book][fields[1].GetUInt32()] = e;
                if (e.Registered)
                    ++state.Registered[book];
            } while (result->NextRow());
        }
        return state;
    }

    std::string LocalName(Player* player, uint8 book, uint32 entry)
    {
        LocaleConstant locale = player->GetSession()->GetSessionDbLocaleIndex();
        if (book == BOOK_ITEM)
        {
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry))
                return proto->GetName(locale);
        }
        else if (CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry))
        {
            std::string name = info->Name;
            if (locale != LOCALE_enUS)
                if (CreatureLocale const* cl = sObjectMgr->GetCreatureLocale(entry))
                    ObjectMgr::GetLocaleString(cl->Name, locale, name);
            return name;
        }
        return std::to_string(entry);
    }


    // ---- the ForeverCodex add-on -------------------------------------------------------------------------------------------
    // Lines (fields split by '|', records by ';', a record's fields by ','):
    //   B|kills|monStep|monPer|itemStep|itemPer|bonus|monCount|itemCount   start of a full copy (the add-on clears its books)
    //   M|entry,progress,registered,displayId,classification,name;...      monster records
    //   I|entry;entry;...                                                  registered items
    //   E                                                                  end of the full copy
    //   m|entry,progress,registered,displayId,classification,name          one monster changed
    //   i|entry                                                            one item registered
    //   S|bonus|monCount|itemCount                                         totals changed
    namespace Net
    {
        constexpr char const* PREFIX = "FCODEX";
        constexpr std::size_t MAX_TEXT = 240;

        void Send(Player* player, std::string const& body)
        {
            WorldSession* session = player->GetSession();
            if (!session || session->IsBot())
                return;
            // sender == receiver: the client hands a self-addressed add-on whisper straight to CHAT_MSG_ADDON (as HitFeel does)
            WorldPackets::Chat::Chat packet;
            packet.Initialize(CHAT_MSG_WHISPER, LANG_ADDON, player, player, body, 0, "", DEFAULT_LOCALE, PREFIX);
            session->SendPacket(packet.Write());
        }

        std::string Clean(std::string text)
        {
            for (char& c : text)
                if (c == '|' || c == ';' || c == ',')
                    c = ' ';
            return text;
        }

        std::string MonsterRecord(Player* player, uint32 entry, Entry const& e)
        {
            uint32 display = 0, classification = 0;
            if (CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry))
            {
                if (CreatureModel const* model = info->GetFirstValidModel())
                    display = model->CreatureDisplayID;
                classification = uint32(info->Classification);
            }
            return std::to_string(entry) + "," + std::to_string(e.Progress) + "," + (e.Registered ? "1" : "0") + ","
                + std::to_string(display) + "," + std::to_string(classification) + "," + Clean(LocalName(player, BOOK_MONSTER, entry));
        }

        std::string Totals(State const& state)
        {
            return std::to_string(state.AppliedBonus) + "|" + std::to_string(state.Registered[BOOK_MONSTER]) + "|"
                + std::to_string(state.Registered[BOOK_ITEM]);
        }

        // Sends lines that start with 'head', packing records up to MAX_TEXT bytes a line.
        void SendPacked(Player* player, std::string const& head, std::vector<std::string> const& records)
        {
            std::string line = head;
            bool any = false;
            for (std::string const& record : records)
            {
                if (any && line.size() + 1 + record.size() > MAX_TEXT)
                {
                    Send(player, line);
                    line = head;
                    any = false;
                }
                line += (any ? ";" : "") + record;
                any = true;
            }
            if (any)
                Send(player, line);
        }

        void SendAll(Player* player)
        {
            if (!IsEnabled())
                return;
            std::vector<std::pair<uint32, Entry>> monsters;
            std::vector<std::string> items;
            std::string totals;
            {
                std::lock_guard lk(Lock);
                auto itr = States.find(player->GetGUID());
                if (itr == States.end())
                    return;
                State const& state = itr->second;
                for (auto const& [entry, e] : state.Books[BOOK_MONSTER])
                    monsters.emplace_back(entry, e);
                for (auto const& [entry, e] : state.Books[BOOK_ITEM])
                    if (e.Registered)
                        items.push_back(std::to_string(entry));
                totals = Totals(state);
            }
            std::vector<std::string> monsterRecords;
            monsterRecords.reserve(monsters.size());
            for (auto const& [entry, e] : monsters)
                monsterRecords.push_back(MonsterRecord(player, entry, e));

            Send(player, "B|" + std::to_string(std::max<uint32>(1, Cfg("Codex.Monster.KillsToRegister", 3))) + "|"
                + std::to_string(Step(BOOK_MONSTER)) + "|" + std::to_string(PerStep(BOOK_MONSTER)) + "|"
                + std::to_string(Step(BOOK_ITEM)) + "|" + std::to_string(PerStep(BOOK_ITEM)) + "|" + totals);
            SendPacked(player, "M|", monsterRecords);
            SendPacked(player, "I|", items);
            Send(player, "E");
        }
    }

    // One more step towards registering 'entry'; announces a registration and a reached reward.
    void Advance(Player* player, uint8 book, uint32 entry, uint32 needed, bool quiet = false)
    {
        bool registered = false, milestone = false;
        uint32 count = 0;
        int32 bonus = 0;
        Entry copy;
        std::string totals;
        {
            std::lock_guard lk(Lock);
            auto stateItr = States.find(player->GetGUID());
            if (stateItr == States.end())
                return;
            State& state = stateItr->second;
            Entry& e = state.Books[book][entry];
            if (e.Registered)
                return;
            ++e.Progress;
            if (e.Progress >= std::max<uint32>(1, needed))
            {
                e.Registered = true;
                registered = true;
                count = ++state.Registered[book];
                milestone = count % Step(book) == 0;
                ApplyBonus(player, state);
                bonus = state.AppliedBonus;
                state.LastName[book] = LocalName(player, book, entry);
            }
            SaveEntry(player, book, entry, e);
            copy = e;
            totals = Net::Totals(state);
        }

        if (!quiet)
        {
            if (book == BOOK_MONSTER)
                Net::Send(player, "m|" + Net::MonsterRecord(player, entry, copy));
            else if (registered)
                Net::Send(player, "i|" + std::to_string(entry));
            if (registered)
                Net::Send(player, "S|" + totals);
        }

        if (!registered || quiet)
            return;
        ChatHandler handler(player->GetSession());
        std::string const name = LocalName(player, book, entry);
        if (sConfigMgr->GetBoolDefault("Codex.ShowRegister", true, true))
            handler.PSendSysMessage("|cff00ccff[%s]|r %s 등록! (%u종)", BookName(book), name.c_str(), count);
        if (milestone)
        {
            handler.PSendSysMessage("|cffff8000[%s]|r %u종 달성! 모든 능력치 +%u (도감 보너스 합계 +%d)", BookName(book), count, PerStep(book), bonus);
            player->GetSession()->SendNotification("%s %u종 달성!", BookName(book), count);
            if (uint32 sound = Cfg("Codex.Sound", 8960))
                player->PlayDirectSound(sound, player);
        }
    }

    bool CountsForItemBook(ItemTemplate const* proto)
    {
        if (!proto || proto->GetQuality() < Cfg("Codex.Item.MinQuality", ITEM_QUALITY_UNCOMMON))
            return false;
        if (proto->GetClass() != ITEM_CLASS_WEAPON && proto->GetClass() != ITEM_CLASS_ARMOR)
            return false;
        InventoryType invType = proto->GetInventoryType();
        return invType != INVTYPE_NON_EQUIP && invType != INVTYPE_BODY && invType != INVTYPE_TABARD;
    }

    std::vector<std::string> GetLines(Player* player)
    {
        std::vector<std::string> lines;
        if (!IsEnabled())
            return lines;
        std::lock_guard lk(Lock);
        auto itr = States.find(player->GetGUID());
        if (itr == States.end())
            return lines;
        State const& state = itr->second;
        for (uint8 book = 0; book < MAX_BOOKS; ++book)
        {
            uint32 const count = state.Registered[book];
            uint32 const step = Step(book);
            uint32 const next = (count / step + 1) * step;
            lines.push_back(std::string(BookName(book)) + ": " + std::to_string(count) + "종 (다음 보상 " + std::to_string(next) + "종, "
                + std::to_string(next - count) + "종 남음)");
            if (!state.LastName[book].empty())
                lines.push_back("  최근 등록: " + state.LastName[book]);
        }
        lines.push_back("|cff00ff00도감 보너스: 모든 능력치 +" + std::to_string(state.AppliedBonus) + "|r");
        lines.push_back("몬스터는 " + std::to_string(std::max<uint32>(1, Cfg("Codex.Monster.KillsToRegister", 3)))
            + "번 잡으면, 장비는 얻으면 등록됩니다");
        return lines;
    }
}

using namespace Codex;

class player_codex : public PlayerScript
{
public:
    player_codex() : PlayerScript("player_codex") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (player->GetSession()->IsBot())
            return;
        State loaded = Load(player->GetGUID());
        {
            std::lock_guard lk(Lock);
            State& state = States[player->GetGUID()] = std::move(loaded);
            state.AppliedBonus = 0;   // a fresh login has no bonus on the stats yet
            ApplyBonus(player, state);
        }
        if (!IsEnabled())
            return;

        // gear the character already has counts for the item book
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (CountsForItemBook(item->GetTemplate()))
                    Advance(player, BOOK_ITEM, item->GetEntry(), 1, true);
        for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
            if (Bag* container = player->GetBagByPos(bag))
                for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                    if (Item* item = container->GetItemByPos(uint8(slot)))
                        if (CountsForItemBook(item->GetTemplate()))
                            Advance(player, BOOK_ITEM, item->GetEntry(), 1, true);

        std::lock_guard lk(Lock);
        State const& state = States[player->GetGUID()];
        ChatHandler(player->GetSession()).PSendSysMessage("|cff00ccff[도감]|r 몬스터 %u종, 아이템 %u종 - 보너스 모든 능력치 +%d",
            state.Registered[BOOK_MONSTER], state.Registered[BOOK_ITEM], state.AppliedBonus);

        // the add-on's copy, once the client is in the world and its add-ons listen
        ObjectGuid const guid = player->GetGUID();
        player->m_Events.AddEventAtOffset([guid]()
        {
            if (Player* online = ObjectAccessor::FindConnectedPlayer(guid))
                Net::SendAll(online);
        }, 6s);
    }

    // The ForeverCodex add-on asks for the books (after a /reload): FCODEX "SYNC", to itself or to its group.
    static void OnAsk(Player* player, std::string const& prefix, std::string const& text)
    {
        if (player && prefix == Net::PREFIX && text == "SYNC" && !player->GetSession()->IsBot())
            Net::SendAll(player);
    }

    void OnAddonMessageSent(Player* player, uint32 /*type*/, std::string const& prefix, std::string const& text, Player* /*receiver*/) override
    {
        OnAsk(player, prefix, text);
    }

    void OnAddonMessageSent(Player* player, uint32 /*type*/, std::string const& prefix, std::string const& text, Group* /*group*/) override
    {
        OnAsk(player, prefix, text);
    }

    void OnLogout(Player* player) override
    {
        std::lock_guard lk(Lock);
        States.erase(player->GetGUID());
    }

    void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
    {
        CharacterDatabase.PExecute("DELETE FROM custom_codex WHERE guid = {}", guid.GetCounter());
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
        if (killed->IsPet() || killed->IsSummon() || killed->IsCritter() || killed->IsTotem() || killed->IsTrigger())
            return;
        if (Player* player = GetRecipient(killer, killed))
            Advance(player, BOOK_MONSTER, killed->GetEntry(), Cfg("Codex.Monster.KillsToRegister", 3));
    }

    void OnLootItem(Player* player, Item* item) override
    {
        if (!player || !item || player->GetSession()->IsBot() || !IsEnabled() || !CountsForItemBook(item->GetTemplate()))
            return;
        Advance(player, BOOK_ITEM, item->GetEntry(), 1);
    }
};

void AddSC_custom_codex()
{
    new player_codex();
}
