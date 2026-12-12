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

// This is where scripts' loading functions should be declared:
void AddClassicScripts();
void AddSC_custom_refine();
void AddSC_custom_hitfeel();
void AddSC_custom_combo();
void AddSC_custom_golden();
void AddSC_custom_restbuff();
void AddSC_custom_affix();
void AddSC_custom_bounty();
void AddSC_custom_treasure();
void AddSC_custom_codex();
void AddSC_custom_proficiency();

// The name of this function should match:
// void Add${NameOfDirectory}Scripts()
void AddCustomScripts()
{
    AddClassicScripts();
    AddSC_custom_refine();
    AddSC_custom_hitfeel();
    AddSC_custom_combo();
    AddSC_custom_golden();
    AddSC_custom_restbuff();
    AddSC_custom_affix();
    AddSC_custom_bounty();
    AddSC_custom_treasure();
    AddSC_custom_codex();
    AddSC_custom_proficiency();
}
