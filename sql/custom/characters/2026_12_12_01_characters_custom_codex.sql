-- Collection books (src/server/scripts/Custom/Codex/custom_codex.cpp): book 0 = monsters (creature entry), 1 = items (item entry).
CREATE TABLE IF NOT EXISTS `custom_codex` (
  `guid` bigint unsigned NOT NULL COMMENT 'character guid',
  `book` tinyint unsigned NOT NULL,
  `entry` int unsigned NOT NULL,
  `progress` int unsigned NOT NULL DEFAULT '0',
  `registered` tinyint unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`guid`,`book`,`entry`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;
