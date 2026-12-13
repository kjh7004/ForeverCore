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

// Classic 1.60 (Forever): the two raids live opened on 9 Dec 2026, Hyjal Summit (map 2981, 20 players, 13 bosses) and
// The Barrow Deeps (map 3052, 10 players, 8 bosses). EARLY VERSION: no sniff of either raid exists yet, so the bosses are
// simple stand-ins (their own SmartAI: melee plus the few spells the client and DBM name for them) that drop the loot the
// public loot reads list. These scripts only keep the boss states, so kills save to the weekly raid lock and the client gets
// ENCOUNTER_START / ENCOUNTER_END / BOSS_KILL. Replace the stand-ins boss by boss as live data appears.
//
// Encounter ids: client 71346 DungeonEncounter (opened by the live keys, raidkeys-1210; Hyjal 3337-3349 also in the live
// hotfix cache, push 114938). 3488 Umbrinoth is in the client too but is not one of the eight bosses live has, so it is left
// out. Creature ids: DBM-Vanilla for Chillhowl 259867 / Well of Sorrow 259866; every other boss is a stand-in entry
// 8387000-8387026 (2026_12_10_90 world SQL) until the live creature is known. Live ids (world 2026_12_10_97, ForeverDB loot
// lists): Bandalar 249790, Old Gloomlurker 250070, Tracker Stillwind 250074, Gharalis 250075, Ancient of Decay 250076,
// Kathris 250077, Khalith 259902, Elder Tangleclaw 259904; part 2 (world 2026_12_10_98): Time-Lost Battalion 263564,
// Sylvestris 257638, Anara 249787, Elder Minderel 253861, Nythus 250078, Amethrax 259907.

#include "ScriptMgr.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "Unit.h"
#include "SpellScript.h"
#include "Unit.h"
#include "classic_dungeon_encounter_tracker.h"

namespace
{
constexpr uint32 CLASSIC_HYJAL_SUMMIT_MAP_ID = 2981;
constexpr uint32 CLASSIC_BARROW_DEEPS_MAP_ID = 3052;

enum ClassicHyjalSummitBosses : uint32
{
    CHS_BANDALAR = 0,           // 3337 Bandalar, Summit Guardian
    CHS_OLD_GLOOMLURKER,        // 3338
    CHS_TIME_LOST_BATTALION,    // 3339
    CHS_SYLVESTRIS,             // 3340 Sylvestris and Stormwraith
    CHS_PRIESTESS_ECLIPSE,      // 3341 Priestess of the Eclipse (Anara Chillwind)
    CHS_RESTORATION_ALARO,      // 3342 The Restoration of Ala'ro (Elder Minderel)
    CHS_TRACKER_STILLWIND,      // 3343
    CHS_ANCIENT_OF_DECAY,       // 3344
    CHS_GHARALIS,               // 3345 Gharalis the Abyssal
    CHS_KATHRIS,                // 3346 Kathris the Haunted
    CHS_COUNCIL_OF_THORNS,      // 3347
    CHS_NYTHUS,                 // 3348 Nythus the Dreambound
    CHS_WILD_KING,              // 3349 The Wild King
    CHS_MAX
};

enum ClassicBarrowDeepsBosses : uint32
{
    CBD_CHILLHOWL = 0,          // 3491 Yeti (Chillhowl)
    CBD_ELDER_TANGLECLAW,       // 3486 Furbolg Shaman (Elder Tangleclaw)
    CBD_KHALITH,                // 3489 Khalith the Dreadspinner
    CBD_WELL_OF_SORROW,         // 3483
    CBD_AMETHRAX,               // 3484
    CBD_DELLYNAR,               // 3487 Del'lynar Songwood
    CBD_RAVUS_DARLISSA,         // 3485 Torment of the Sayaad (Ravus and Darlissa)
    CBD_SONYA,                  // 3490 The Fallen Warden (Sonya Darkhallow)
    CBD_MAX
};

constexpr ClassicDungeonBossEntry ClassicHyjalSummitBossEntries[] =
{
    { CHS_BANDALAR, 249790 },
    { CHS_OLD_GLOOMLURKER, 250070 },
    { CHS_TIME_LOST_BATTALION, 263564 },
    { CHS_SYLVESTRIS, 257638 },            // Sylvestris Dusksong
    { CHS_SYLVESTRIS, 8387004 },            // Stormwraith, her hippogryph: both must die
    { CHS_PRIESTESS_ECLIPSE, 249787 },
    { CHS_RESTORATION_ALARO, 253861 },
    { CHS_TRACKER_STILLWIND, 250074 },
    { CHS_ANCIENT_OF_DECAY, 250076 },
    { CHS_GHARALIS, 250075 },
    { CHS_KATHRIS, 250077 },
    { CHS_COUNCIL_OF_THORNS, 8387011 },     // three council members, all must die
    { CHS_COUNCIL_OF_THORNS, 8387012 },
    { CHS_COUNCIL_OF_THORNS, 8387013 },
    { CHS_NYTHUS, 250078 },
    { CHS_WILD_KING, 8387015 }
};

constexpr ClassicDungeonBossEntry ClassicBarrowDeepsBossEntries[] =
{
    { CBD_CHILLHOWL, 259867 },
    { CBD_ELDER_TANGLECLAW, 259904 },
    { CBD_KHALITH, 259902 },
    { CBD_WELL_OF_SORROW, 259866 },
    { CBD_AMETHRAX, 259907 },
    { CBD_DELLYNAR, 8387025 },
    { CBD_RAVUS_DARLISSA, 8387023 },        // Ravus
    { CBD_RAVUS_DARLISSA, 8387024 },        // Darlissa: both must die
    { CBD_SONYA, 8387026 }
};

// one Server.log line per boss state change, so a test run can check pulls, wipes and kills without a client
void ClassicForeverRaidLogBossState(InstanceScript const& script, char const* raid, uint32 bossId, EncounterState state)
{
    TC_LOG_INFO("server.raids", "[raids] {} instance {} boss {} state {}", raid, script.instance->GetInstanceId(), bossId, InstanceScript::GetBossStateName(state));
}
}

class classic_instance_hyjal_summit : public InstanceMapScript
{
public:
    classic_instance_hyjal_summit() : InstanceMapScript("classic_instance_hyjal_summit", CLASSIC_HYJAL_SUMMIT_MAP_ID) { }

    struct classic_instance_hyjal_summit_InstanceScript : public InstanceScript
    {
        classic_instance_hyjal_summit_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders("CHS");
            SetBossNumber(CHS_MAX);
            static constexpr DungeonEncounterData encounters[] =
            {
                { CHS_BANDALAR, {{ 3337 }} },
                { CHS_OLD_GLOOMLURKER, {{ 3338 }} },
                { CHS_TIME_LOST_BATTALION, {{ 3339 }} },
                { CHS_SYLVESTRIS, {{ 3340 }} },
                { CHS_PRIESTESS_ECLIPSE, {{ 3341 }} },
                { CHS_RESTORATION_ALARO, {{ 3342 }} },
                { CHS_TRACKER_STILLWIND, {{ 3343 }} },
                { CHS_ANCIENT_OF_DECAY, {{ 3344 }} },
                { CHS_GHARALIS, {{ 3345 }} },
                { CHS_KATHRIS, {{ 3346 }} },
                { CHS_COUNCIL_OF_THORNS, {{ 3347 }} },
                { CHS_NYTHUS, {{ 3348 }} },
                { CHS_WILD_KING, {{ 3349 }} }
            };
            LoadDungeonEncounterData(encounters);
        }

        ClassicDungeonEncounterTracker _encounterTracker{ *this, ClassicHyjalSummitBossEntries };

        bool SetBossState(uint32 id, EncounterState state) override
        {
            EncounterState const old = GetBossState(id);
            if (!InstanceScript::SetBossState(id, state))
                return false;
            if (old != state)
                ClassicForeverRaidLogBossState(*this, "Hyjal Summit", id, state);
            return true;
        }

        void OnCreatureCreate(Creature* creature) override
        {
            InstanceScript::OnCreatureCreate(creature);
            _encounterTracker.OnCreatureCreate(creature);
        }

        void OnCreatureRemove(Creature* creature) override
        {
            InstanceScript::OnCreatureRemove(creature);
            _encounterTracker.OnCreatureRemove(creature);
        }

        void OnUnitDeath(Unit* unit) override
        {
            _encounterTracker.OnUnitDeath(unit);
        }

        void Update(uint32 diff) override
        {
            _encounterTracker.Update(diff);
        }
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new classic_instance_hyjal_summit_InstanceScript(map);
    }
};

class classic_instance_barrow_deeps : public InstanceMapScript
{
public:
    classic_instance_barrow_deeps() : InstanceMapScript("classic_instance_barrow_deeps", CLASSIC_BARROW_DEEPS_MAP_ID) { }

    struct classic_instance_barrow_deeps_InstanceScript : public InstanceScript
    {
        classic_instance_barrow_deeps_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders("CBD");
            SetBossNumber(CBD_MAX);
            static constexpr DungeonEncounterData encounters[] =
            {
                { CBD_CHILLHOWL, {{ 3491 }} },
                { CBD_ELDER_TANGLECLAW, {{ 3486 }} },
                { CBD_KHALITH, {{ 3489 }} },
                { CBD_WELL_OF_SORROW, {{ 3483 }} },
                { CBD_AMETHRAX, {{ 3484 }} },
                { CBD_DELLYNAR, {{ 3487 }} },
                { CBD_RAVUS_DARLISSA, {{ 3485 }} },
                { CBD_SONYA, {{ 3490 }} }
            };
            LoadDungeonEncounterData(encounters);
        }

        ClassicDungeonEncounterTracker _encounterTracker{ *this, ClassicBarrowDeepsBossEntries };

        bool SetBossState(uint32 id, EncounterState state) override
        {
            EncounterState const old = GetBossState(id);
            if (!InstanceScript::SetBossState(id, state))
                return false;
            if (old != state)
                ClassicForeverRaidLogBossState(*this, "Barrow Deeps", id, state);
            return true;
        }

        void OnCreatureCreate(Creature* creature) override
        {
            InstanceScript::OnCreatureCreate(creature);
            _encounterTracker.OnCreatureCreate(creature);
        }

        void OnCreatureRemove(Creature* creature) override
        {
            InstanceScript::OnCreatureRemove(creature);
            _encounterTracker.OnCreatureRemove(creature);
        }

        void OnUnitDeath(Unit* unit) override
        {
            _encounterTracker.OnUnitDeath(unit);
        }

        void Update(uint32 diff) override
        {
            _encounterTracker.Update(diff);
        }
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new classic_instance_barrow_deeps_InstanceScript(map);
    }
};

// Ancient of Decay (250076), Putrefaction. Client spell data: the 8 s channel 1258974 ticks 1259290 every second; 1259290 is a
// dummy on up to 3 enemies within 28 yd. Each hit sends the missile 1259678 at that player, which lands as 1315449 and summons
// a Fungi (274411) on the spot; the Fungi casts Spore Explosion 1315458 (world SQL 2026_12_10_99). The dummy has no effect of
// its own, so this script does that step. 1315449 is cast straight at the player (it is a missile itself, speed 1000): our core
// hands 1259678's trigger the boss as target, and 1315449 is flagged only-on-player, so that chain summoned nothing (r9 test).
class classic_spell_ancient_of_decay_putrefaction : public SpellScript
{
    static constexpr uint32 SPELL_PUTREFACTION_SUMMON_FUNGI = 1315449;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_PUTREFACTION_SUMMON_FUNGI });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target)
            return;

        TC_LOG_DEBUG("server.raids", "[raids] Putrefaction: Fungi at {}", target->GetName());
        caster->CastSpell(target, SPELL_PUTREFACTION_SUMMON_FUNGI, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(classic_spell_ancient_of_decay_putrefaction::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Putrefaction channel 1258974: effect 1 is a stun on the boss itself (it stands still for the 8 s). Our core stops every
// current cast when a stun lands (Unit::SetStunned -> CastStop), which would end this channel the moment it starts, even
// though the spell is flagged usable while stunned. So the stun's default handler is skipped here; a channelling creature
// neither moves nor swings anyway, so the fight looks the same.
class classic_aura_ancient_of_decay_putrefaction_channel : public AuraScript
{
    void PreventSelfStun(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        OnEffectApply += AuraEffectApplyFn(classic_aura_ancient_of_decay_putrefaction_channel::PreventSelfStun, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove += AuraEffectRemoveFn(classic_aura_ancient_of_decay_putrefaction_channel::PreventSelfStun, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_classic_instance_forever_raids()
{
    new classic_instance_hyjal_summit();
    new classic_instance_barrow_deeps();
    RegisterSpellScript(classic_spell_ancient_of_decay_putrefaction);
    RegisterSpellScript(classic_aura_ancient_of_decay_putrefaction_channel);
}
