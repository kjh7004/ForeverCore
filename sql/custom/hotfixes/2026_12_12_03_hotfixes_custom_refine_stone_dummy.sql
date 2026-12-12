-- Refine stone use spell 9100100: Effect 54 (temporary enchant) -> 3 (dummy). FOR THE HOTFIXES DATABASE.
-- In game the client refused every target ("그 물건은 잘못된 대상입니다", even a dagger): in the koKR 71346 data every
-- temporary / permanent enchant spell has a SpellEquippedItems class, none goes without one. Item target spells without a
-- class use other effects (salvage, alter item, dummy ...). The server never casts the spell (item_refine_stone answers the
-- use), so the effect only decides what the client lets the player click. New hotfix id so the client takes the new row.
UPDATE `spell_effect` SET `Effect` = 3 WHERE `ID` = 9100100;
DELETE FROM `hotfix_data` WHERE `Id` = 26123101;
INSERT INTO `hotfix_data` (`Id`,`UniqueId`,`TableHash`,`RecordId`,`Status`,`VerifiedBuild`) VALUES
(26123101,26123101,4030871717,9100100,1,70707);
