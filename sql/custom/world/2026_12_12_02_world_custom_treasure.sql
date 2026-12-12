-- Treasure chest (src/server/scripts/Custom/Treasure/custom_treasure.cpp, go_custom_treasure_chest), gameobject 9100010.
-- FOR THE WORLD DATABASE. Model and size come from the first Classic chest found below (Battered Chest 2843 first).
-- Type 10 (goober) with no lock: one click opens it and the script gives the reward. Never spawned by the database:
-- the script summons it where a creature fell.
DELETE FROM `gameobject_template` WHERE `entry` = 9100010;
INSERT INTO `gameobject_template` (`entry`,`type`,`displayId`,`name`,`IconName`,`castBarCaption`,`unk1`,`size`,`Data0`,`Data1`,`Data2`,`Data3`,`Data4`,`Data5`,`Data6`,`Data7`,`Data8`,`Data9`,`Data10`,`Data11`,`Data12`,`Data13`,`Data14`,`Data15`,`Data16`,`Data17`,`Data18`,`Data19`,`Data20`,`Data21`,`Data22`,`Data23`,`Data24`,`Data25`,`Data26`,`Data27`,`Data28`,`Data29`,`Data30`,`Data31`,`Data32`,`Data33`,`Data34`,`ContentTuningId`,`RequiredLevel`,`AIName`,`ScriptName`,`StringId`,`VerifiedBuild`)
SELECT 9100010,10,`displayId`,'보물 상자','','','',`size`,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,'','go_custom_treasure_chest',NULL,0
FROM `gameobject_template` WHERE `entry` IN (2843, 2844, 2850, 106318, 75293, 3714) AND `displayId` <> 0
ORDER BY FIELD(`entry`, 2843, 2844, 2850, 106318, 75293, 3714) LIMIT 1;
