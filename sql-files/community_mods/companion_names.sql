-- Add per-instance companion names before deploying the new servers, even
-- when using stock-width name packets. Run against the main rAthena database.
SET @companion_name_ddl = IF(
  EXISTS (SELECT 1 FROM information_schema.COLUMNS
          WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mercenary' AND COLUMN_NAME = 'name'),
  'SELECT ''mercenary.name already exists''',
  CONCAT('ALTER TABLE `mercenary` ADD COLUMN `name` varchar(127) NOT NULL DEFAULT ', QUOTE(''))
);
PREPARE companion_name_stmt FROM @companion_name_ddl;
EXECUTE companion_name_stmt;
DEALLOCATE PREPARE companion_name_stmt;

SET @companion_name_ddl = IF(
  EXISTS (SELECT 1 FROM information_schema.COLUMNS
          WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'elemental' AND COLUMN_NAME = 'name'),
  'SELECT ''elemental.name already exists''',
  CONCAT('ALTER TABLE `elemental` ADD COLUMN `name` varchar(127) NOT NULL DEFAULT ', QUOTE(''))
);
PREPARE companion_name_stmt FROM @companion_name_ddl;
EXECUTE companion_name_stmt;
DEALLOCATE PREPARE companion_name_stmt;