-- Run on the main and log rAthena databases with servers stopped. Back up first.
-- Preserve the existing column character sets, defaults and indexes.
DELIMITER //
DROP PROCEDURE IF EXISTS upgrade_names_20260905//
CREATE PROCEDURE upgrade_names_20260905()
BEGIN
    DECLARE finished INT DEFAULT 0;
    DECLARE table_name_value VARCHAR(64);
    DECLARE column_name_value VARCHAR(64);
    DECLARE charset_value VARCHAR(64);
    DECLARE collation_value VARCHAR(64);
    DECLARE nullable_value VARCHAR(3);
    DECLARE default_value LONGTEXT;
    DECLARE comment_value TEXT;
    DECLARE datatype_value VARCHAR(64);
    DECLARE extra_value VARCHAR(256);
    DECLARE pass_number INT DEFAULT 0;
    DECLARE name_columns CURSOR FOR
        SELECT c.TABLE_NAME, c.COLUMN_NAME, c.CHARACTER_SET_NAME, c.COLLATION_NAME,
               c.IS_NULLABLE, c.COLUMN_DEFAULT, c.COLUMN_COMMENT, c.DATA_TYPE, c.EXTRA
        FROM information_schema.COLUMNS c
        WHERE c.TABLE_SCHEMA = DATABASE() AND (
            (c.TABLE_NAME = 'char' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'charlog' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'party' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'party_bookings' AND c.COLUMN_NAME IN ('char_name')) OR
            (c.TABLE_NAME = 'guild' AND c.COLUMN_NAME IN ('name', 'master')) OR
            (c.TABLE_NAME = 'guild_alliance' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'guild_expulsion' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'guild_storage_log' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME IN ('mercenary', 'elemental') AND c.COLUMN_NAME = 'name') OR
            (c.TABLE_NAME = 'homunculus' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'pet' AND c.COLUMN_NAME IN ('name')) OR
            (c.TABLE_NAME = 'mail' AND c.COLUMN_NAME IN ('send_name', 'dest_name')) OR
            (c.TABLE_NAME = 'auction' AND c.COLUMN_NAME IN ('seller_name', 'buyer_name')) OR
            (c.TABLE_NAME = 'atcommandlog' AND c.COLUMN_NAME IN ('char_name')) OR
            (c.TABLE_NAME = 'branchlog' AND c.COLUMN_NAME IN ('char_name')) OR
            (c.TABLE_NAME = 'npclog' AND c.COLUMN_NAME IN ('char_name')) OR
            (c.TABLE_NAME = 'chatlog' AND c.COLUMN_NAME IN ('dst_charname'))
        );
    DECLARE CONTINUE HANDLER FOR NOT FOUND SET finished = 1;


    WHILE pass_number < 2 DO
        SET finished = 0;
        OPEN name_columns;
        names_loop: LOOP
            FETCH name_columns INTO table_name_value, column_name_value, charset_value, collation_value,
                                    nullable_value, default_value, comment_value, datatype_value, extra_value;
            IF finished <> 0 THEN LEAVE names_loop; END IF;
            IF pass_number = 0 THEN
                IF datatype_value NOT IN ('char', 'varchar') OR extra_value <> '' THEN
                    SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'Name migration aborted: unsupported custom name column definition';
                END IF;
                SET @name_migration_sql = CONCAT('SELECT COUNT(*) INTO @name_migration_bad_names FROM `', table_name_value,
                    '` WHERE OCTET_LENGTH(`', column_name_value, '`) > 127');
                PREPARE name_migration_stmt FROM @name_migration_sql;
                EXECUTE name_migration_stmt;
                DEALLOCATE PREPARE name_migration_stmt;
                IF @name_migration_bad_names <> 0 THEN
                    SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'Name migration aborted: existing name exceeds 127 bytes';
                END IF;
            ELSE
                SET @name_migration_sql = CONCAT('ALTER TABLE `', table_name_value, '` MODIFY `', column_name_value,
                    '` VARCHAR(127) CHARACTER SET ', charset_value, ' COLLATE ', collation_value,
                    IF(nullable_value = 'YES', ' NULL', ' NOT NULL'),
                    CASE
                        WHEN default_value IS NULL THEN IF(nullable_value = 'YES', ' DEFAULT NULL', '')
                        WHEN LOCATE('MariaDB', VERSION()) <> 0 THEN CONCAT(' DEFAULT ', default_value)
                        ELSE CONCAT(' DEFAULT ', QUOTE(default_value))
                    END,
                    ' COMMENT ', QUOTE(comment_value));
                PREPARE name_migration_stmt FROM @name_migration_sql;
                EXECUTE name_migration_stmt;
                DEALLOCATE PREPARE name_migration_stmt;
            END IF;
        END LOOP;
        CLOSE name_columns;
        SET pass_number = pass_number + 1;
    END WHILE;

END//
CALL upgrade_names_20260905()//
DROP PROCEDURE upgrade_names_20260905//
DELIMITER ;
