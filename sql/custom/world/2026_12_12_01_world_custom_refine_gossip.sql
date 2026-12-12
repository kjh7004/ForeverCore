-- Refine Master (9100000) talk fix.
-- Player::CanSeeGossipOn strips the gossip flag from creatures with no creature_template_gossip menu that has a
-- gossip_menu row, so the client showed no speech cursor and never sent gossip hello. The script
-- (npc_refine_master) still builds the real menu in OnGossipHello; this row only makes the npc talkable.
DELETE FROM `gossip_menu` WHERE `MenuID` = 9100000;
INSERT INTO `gossip_menu` (`MenuID`,`TextID`,`VerifiedBuild`) VALUES (9100000,68,0);

DELETE FROM `creature_template_gossip` WHERE `CreatureID` = 9100000;
INSERT INTO `creature_template_gossip` (`CreatureID`,`MenuID`,`VerifiedBuild`) VALUES (9100000,9100000,0);
