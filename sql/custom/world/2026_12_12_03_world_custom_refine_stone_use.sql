-- Refine stones 9100001-9100003 run item_refine_stone (custom_refine.cpp) when used: refine the clicked gear or combine
-- three stones of one grade. FOR THE WORLD DATABASE. The use spell itself: hotfixes 2026_12_12_02_hotfixes_custom_refine_stone_use.sql
DELETE FROM `item_script_names` WHERE `Id` BETWEEN 9100001 AND 9100003;
INSERT INTO `item_script_names` (`Id`,`ScriptName`) VALUES
(9100001,'item_refine_stone'),
(9100002,'item_refine_stone'),
(9100003,'item_refine_stone');
