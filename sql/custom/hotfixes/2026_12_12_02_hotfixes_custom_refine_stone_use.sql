-- Refine stones become usable (right click a stone, then click the item), like a sharpening stone. FOR THE HOTFIXES DATABASE.
-- New spell 9100100 "강화" is a copy of Sharpen Blade 2828 (Rough Sharpening Stone 2862, koKR 71346 client data) with: no
-- SpellEquippedItems row (2828 has class 2 = weapons only), so any item can be clicked; instant (CastingTimeIndex 1 instead of 14);
-- enchant 0. The spell is never cast: custom_refine.cpp (item_refine_stone, item_script_names) handles the use and answers the
-- client. Stones 9100001-9100003 get it as their use effect (ItemEffect 9100101-9100103, TriggerType 0, no charges: the
-- script removes the stones it uses). Their tooltip text is updated too. hotfix_data ids 26123001-26123099.
DELETE FROM `spell_name` WHERE `ID` = 9100100;
INSERT INTO `spell_name` (`ID`,`Name`,`VerifiedBuild`) VALUES (9100100,'강화',70707);
DELETE FROM `spell_misc` WHERE `ID` = 9100100;
INSERT INTO `spell_misc` (`ID`,`Attributes1`,`Attributes2`,`Attributes3`,`Attributes4`,`Attributes5`,`Attributes6`,`Attributes7`,`Attributes8`,`Attributes9`,`Attributes10`,`Attributes11`,`Attributes12`,`Attributes13`,`Attributes14`,`Attributes15`,`Attributes16`,`Attributes17`,`DifficultyID`,`CastingTimeIndex`,`DurationIndex`,`PvPDurationIndex`,`RangeIndex`,`SchoolMask`,`Speed`,`LaunchDelay`,`MinDuration`,`SpellIconFileDataID`,`ActiveIconFileDataID`,`ContentTuningID`,`ShowFutureSpellPlayerConditionID`,`SpellVisualScript`,`ActiveSpellVisualScript`,`SpellID`,`VerifiedBuild`) VALUES
(9100100,262144,0,0,0,0,0,0,0,0,0,0,0,0,0,0,8192,0,0,1,0,0,1,1,0,0,0,136235,0,0,0,0,0,9100100,70707);
DELETE FROM `spell_effect` WHERE `ID` = 9100100;
INSERT INTO `spell_effect` (`ID`,`EffectAura`,`DifficultyID`,`EffectIndex`,`Effect`,`EffectAmplitude`,`EffectAttributes`,`EffectAuraPeriod`,`EffectBonusCoefficient`,`EffectChainAmplitude`,`EffectChainTargets`,`EffectItemType`,`EffectMechanic`,`EffectPointsPerResource`,`EffectPosFacing`,`EffectRealPointsPerLevel`,`EffectTriggerSpell`,`BonusCoefficientFromAP`,`PvpMultiplier`,`Coefficient`,`Variance`,`ResourceCoefficient`,`GroupSizeBasePointsCoefficient`,`EffectBasePoints`,`ScalingClass`,`TargetNodeGraph`,`EffectMiscValue1`,`EffectMiscValue2`,`EffectRadiusIndex1`,`EffectRadiusIndex2`,`EffectSpellClassMask1`,`EffectSpellClassMask2`,`EffectSpellClassMask3`,`EffectSpellClassMask4`,`ImplicitTarget1`,`ImplicitTarget2`,`SpellID`,`VerifiedBuild`) VALUES
(9100100,0,0,0,54,0,0,0,0,1,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,9100100,70707);
DELETE FROM `spell_target_restrictions` WHERE `ID` = 9100100;
INSERT INTO `spell_target_restrictions` (`ID`,`DifficultyID`,`ConeDegrees`,`MaxTargets`,`MaxTargetLevel`,`TargetCreatureType`,`Targets`,`Width`,`SpellID`,`VerifiedBuild`) VALUES
(9100100,0,0,0,0,0,16,0,9100100,70707);
DELETE FROM `spell_interrupts` WHERE `ID` = 9100100;
INSERT INTO `spell_interrupts` (`ID`,`DifficultyID`,`InterruptFlags`,`AuraInterruptFlags1`,`AuraInterruptFlags2`,`ChannelInterruptFlags1`,`ChannelInterruptFlags2`,`SpellID`,`VerifiedBuild`) VALUES
(9100100,0,15,0,0,0,0,9100100,70707);
DELETE FROM `spell_x_spell_visual` WHERE `ID` = 9100100;
INSERT INTO `spell_x_spell_visual` (`ID`,`DifficultyID`,`SpellVisualID`,`Probability`,`Flags`,`Priority`,`SpellIconFileID`,`ActiveIconFileID`,`ViewerUnitConditionID`,`ViewerPlayerConditionID`,`CasterUnitConditionID`,`CasterPlayerConditionID`,`SpellID`,`VerifiedBuild`) VALUES
(9100100,0,3324,1,0,1,0,0,0,0,0,0,9100100,70707);

-- Spell.db2 (no server store): blob = NameSubtext, NUL, Description, NUL, AuraDescription, NUL
DELETE FROM `hotfix_blob` WHERE `TableHash` = 3776013982 AND `RecordId` = 9100100;
INSERT INTO `hotfix_blob` (`TableHash`,`RecordId`,`locale`,`Blob`,`VerifiedBuild`) VALUES
(3776013982,9100100,'koKR',CONCAT('',CHAR(0),'장비를 클릭하면 강화합니다 (+1~+7 하급, +8~+12 상급, +13~+15 신비한 강화석). 같은 강화석을 클릭하면 3개를 한 단계 위 강화석 1개로 합성합니다.',CHAR(0),'',CHAR(0)),70707),
(3776013982,9100100,'enUS',CONCAT('',CHAR(0),'장비를 클릭하면 강화합니다 (+1~+7 하급, +8~+12 상급, +13~+15 신비한 강화석). 같은 강화석을 클릭하면 3개를 한 단계 위 강화석 1개로 합성합니다.',CHAR(0),'',CHAR(0)),70707);

DELETE FROM `item_effect` WHERE `ID` BETWEEN 9100101 AND 9100103;
INSERT INTO `item_effect` (`ID`,`LegacySlotIndex`,`TriggerType`,`Charges`,`CoolDownMSec`,`CategoryCoolDownMSec`,`SpellCategoryID`,`SpellID`,`ChrSpecializationID`,`PlayerConditionID`,`VerifiedBuild`) VALUES
(9100101,0,0,0,-1,-1,0,9100100,0,0,70707),
(9100102,0,0,0,-1,-1,0,9100100,0,0,70707),
(9100103,0,0,0,-1,-1,0,9100100,0,0,70707);
DELETE FROM `item_x_item_effect` WHERE `ID` BETWEEN 9100101 AND 9100103;
INSERT INTO `item_x_item_effect` (`ID`,`ItemEffectID`,`ItemID`,`VerifiedBuild`) VALUES
(9100101,9100101,9100001,70707),
(9100102,9100102,9100002,70707),
(9100103,9100103,9100003,70707);

UPDATE `item_sparse` SET `Description` = '+1~+7 강화에 쓰는 돌. 오른쪽 클릭 후 장비를 클릭하세요. 3개를 합성하면 상급 강화석이 됩니다.' WHERE `ID` = 9100001;
UPDATE `item_sparse` SET `Description` = '+8~+12 강화에 쓰는 돌. 오른쪽 클릭 후 장비를 클릭하세요. 3개를 합성하면 신비한 강화석이 됩니다.' WHERE `ID` = 9100002;
UPDATE `item_sparse` SET `Description` = '+13~+15 강화에 쓰는 돌. 오른쪽 클릭 후 장비를 클릭하세요.' WHERE `ID` = 9100003;

DELETE FROM `hotfix_data` WHERE `Id` BETWEEN 26123001 AND 26123099;
INSERT INTO `hotfix_data` (`Id`,`UniqueId`,`TableHash`,`RecordId`,`Status`,`VerifiedBuild`) VALUES
(26123001,26123001,1187407512,9100100,1,70707),
(26123002,26123002,3322146344,9100100,1,70707),
(26123003,26123003,4030871717,9100100,1,70707),
(26123004,26123004,3764692828,9100100,1,70707),
(26123005,26123005,1720692227,9100100,1,70707),
(26123006,26123006,666345498,9100100,1,70707),
(26123007,26123007,3776013982,9100100,1,70707),
(26123008,26123008,1073915313,9100101,1,70707),
(26123009,26123009,1073915313,9100102,1,70707),
(26123010,26123010,1073915313,9100103,1,70707),
(26123011,26123011,13330255,9100101,1,70707),
(26123012,26123012,13330255,9100102,1,70707),
(26123013,26123013,13330255,9100103,1,70707),
(26123014,26123014,2442913102,9100001,1,70707),
(26123015,26123015,2442913102,9100002,1,70707),
(26123016,26123016,2442913102,9100003,1,70707);
