-- Daily bounties (src/server/scripts/Custom/Bounty/custom_bounty.cpp): today's bounties of each character.
-- day = year * 1000 + day of the year (server local time, from Bounty.ResetHour).
CREATE TABLE IF NOT EXISTS `custom_bounty` (
  `guid` bigint unsigned NOT NULL COMMENT 'character guid',
  `slot` tinyint unsigned NOT NULL,
  `day` int unsigned NOT NULL,
  `creature_type` tinyint unsigned NOT NULL,
  `need` smallint unsigned NOT NULL,
  `progress` smallint unsigned NOT NULL DEFAULT '0',
  `done` tinyint unsigned NOT NULL DEFAULT '0',
  `bonus_paid` tinyint unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`guid`,`slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;
