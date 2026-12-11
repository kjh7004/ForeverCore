-- Custom refine system (private offline realm): the Refine Master, creature 9100000.
-- FOR THE WORLD DATABASE. Script: src/server/scripts/Custom/Refine/custom_refine.cpp (npc_refine_master)
-- Copies Smith Argus (514, the Goldshire blacksmith) for model, size and stats; friendly to everyone (faction 35),
-- gossip only. Not spawned anywhere: stand where you want him in game and type  .npc add 9100000

DELETE FROM `creature_template` WHERE `entry` = 9100000;
INSERT INTO `creature_template` (`entry`, `name`, `KillCredit1`, `KillCredit2`, `femaleName`, `subname`, `TitleAlt`, `IconName`, `RequiredExpansion`, `VignetteID`, `faction`, `npcflag`, `speed_walk`, `speed_run`, `scale`, `Classification`, `dmgschool`, `BaseAttackTime`, `RangeAttackTime`, `BaseVariance`, `RangeVariance`, `unit_class`, `unit_flags`, `unit_flags2`, `unit_flags3`, `family`, `trainer_class`, `type`, `VehicleId`, `AIName`, `MovementType`, `ExperienceModifier`, `RacialLeader`, `movementId`, `WidgetSetID`, `WidgetSetUnitConditionID`, `RegenHealth`, `CreatureImmunitiesId`, `flags_extra`, `ScriptName`, `StringId`, `VerifiedBuild`)
SELECT 9100000, '강화의 대장장이', 0, 0, `femaleName`, '장비 강화', `TitleAlt`, `IconName`, `RequiredExpansion`, 0, 35, 1, `speed_walk`, `speed_run`, `scale`, `Classification`, `dmgschool`, `BaseAttackTime`, `RangeAttackTime`, `BaseVariance`, `RangeVariance`, `unit_class`, `unit_flags`, `unit_flags2`, `unit_flags3`, `family`, 0, `type`, `VehicleId`, '', 0, `ExperienceModifier`, 0, `movementId`, 0, 0, `RegenHealth`, `CreatureImmunitiesId`, `flags_extra`, 'npc_refine_master', NULL, `VerifiedBuild` FROM `creature_template` WHERE `entry` = 514;

DELETE FROM `creature_template_difficulty` WHERE `Entry` = 9100000;
INSERT INTO `creature_template_difficulty` (`Entry`, `DifficultyID`, `HealthModifier`, `ManaModifier`, `ArmorModifier`, `DamageModifier`, `CreatureDifficultyID`, `TypeFlags`, `VerifiedBuild`)
SELECT 9100000, `DifficultyID`, `HealthModifier`, `ManaModifier`, `ArmorModifier`, `DamageModifier`, `CreatureDifficultyID`, `TypeFlags`, `VerifiedBuild` FROM `creature_template_difficulty` WHERE `Entry` = 514;

DELETE FROM `creature_template_model` WHERE `CreatureID` = 9100000;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`)
SELECT 9100000, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild` FROM `creature_template_model` WHERE `CreatureID` = 514;
