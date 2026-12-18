-- Run against the main rAthena database before deploying the new servers.
SET @name_color_ddl = IF(
  EXISTS (SELECT 1 FROM information_schema.COLUMNS
          WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'char' AND COLUMN_NAME = 'name_color'),
  'SELECT ''char.name_color already exists''',
  'ALTER TABLE `char` ADD COLUMN `name_color` int(11) unsigned NOT NULL DEFAULT 0 AFTER `name`'
);
PREPARE name_color_stmt FROM @name_color_ddl;
EXECUTE name_color_stmt;
DEALLOCATE PREPARE name_color_stmt;
