# Community client mods

Use the matching [modded-WARP0716-main](https://github.com/YlenXWalker/modded-WARP0716-main)
patches on the profiled **2025-07-16 main Ragexe** (build `175220998`). All
custom packet settings ship disabled. Do not send custom packets to stock
clients, and do not mix different name-width builds on one world.
The default rAthena `PACKETVER=20211103` (RagexeRE) still builds; it does not
send the community packets. A successful build alone does not enable the mods.

## Build and database setup

1. Set `#define PACKETVER 20250716` in `src/custom/defines_pre.hpp` on Windows,
   or pass `--enable-packetver=20250716` to `configure` on Linux.
2. For **extended names only**, add `#define COMMUNITY_EXTENDED_NAMES 1` to
   `src/custom/defines_pre.hpp` and select `CustomExtName` in WARP. Leave it
   undefined for stock-width clients, even when using player name colors.
3. Build all server components from the same checkout and with the same
   build flags. Deploy them together; inter-server records are not compatible
   with unmodified servers.
4. Fresh installs use `sql-files/main.sql` and `sql-files/logs.sql` as usual.
   For existing installs, stop the servers and back up both databases. Apply
   `sql-files/community_mods/companion_names.sql` and
   `sql-files/community_mods/name_color.sql` to the main database, even if
   using stock widths and leaving the color packet off. Before
   enabling extended names, also apply `sql-files/community_mods/extended_names.sql`
   to the main **and** log databases. These scripts assume the stock rAthena
   table names. Restore the backup and matching builds for rollback; do not
   switch back to stock widths while keeping identities over 23 encoded bytes.

The extended layout makes 128 bytes available for a name field, including
the terminating NUL. Account credentials, skill identifiers, clan labels and
guild position labels keep their own widths. This port uses a build-time
choice, not the private fork's runtime layout setting. Treat extended mode as
experimental until your paired client has passed the relevant gameplay checks.

If character selection shows `CHARACTER_INFO2 size error!!` and reports
`size : 279`, the client expects extended character records. The 2025-07-16
stock-width build sends 175-byte records; the extended build sends 279-byte
records. Check that the running char-server was built from the same checkout
with the same build flags as the other servers. To use that client, rebuild with
`PACKETVER=20250716` and `COMMUNITY_EXTENDED_NAMES=1`, complete the database
setup above, and start the matching binaries together. To keep stock widths,
re-export the client from a clean input without `CustomExtName`. Name-color
settings do not change the character-record size.

## Player names

Select `CustomPlayerNameColor` and enable `feature.custom_name_color_packet`
in `conf/battle/feature.conf` or a local override. The color is persisted in
`char.name_color` and travels in the `0x0BB7` EXTN packet. Use `@namecolor RRGGBB`,
`@namecolor off`, or the script commands `setnamecolor <color>{,<char id>}` and
`getnamecolor({<char id>})`. The default color is encoded as zero. Grant
atcommand permissions only to the desired groups.

In extended mode, use `Visible name::UniqueScriptName` for long NPC names.
The visible name can use 127 encoded bytes; the script identifier retains
its original 50-byte limit.

## Item names and enchant grades

1. Select `CustomColoredItemName` in WARP and enable
   `feature.custom_item_color_packet`. No additional item SQL is needed.
2. Copy the templates from `db/import-tmpl/` into `db/import/` as needed.
   The shipped item-color table has no entries; enabling the packet alone
   can show grade colors while leaving item names unchanged. Add an entry
   under `Body:` of `db/import/item_color_db.yml`, for example:

   ```yaml
   Body:
     - ItemId: 1201
       Color: 0x00FF00
   ```

   `ItemName` is an optional exact client spelling for legacy text matching.
   An `ItemId` is sufficient for the current renderer; the server does not
   infer a client name from the rAthena item database. Test with an identified,
   ungraded Knife (1201) in Inventory or Item Description: a configured grade
   color takes precedence over the item-ID color.
3. For grade colors, also select `CustomColoredEnchantGradeName` and enable
   `feature.custom_grade_color_packet`. Set grade-to-RGB values in
   `enchantgrade_color_db.yml`. `feature.custom_floor_item_grade` additionally
   sends grades for identified floor items. Color table and floor metadata use
   `0x0BDD` (ICOL/ICL2) and `0x0BEF` (FGC1), respectively.
4. For custom grade **labels**, select `CustomEnchantGradeLabels` and edit
   the WARP file `Inputs/enchant_grade.yml`. The client uses the numeric grade;
   it does not use the server label as display text.
5. Restart or run `@itemcolorreload` after changing the color databases; after
   disabling a packet setting, reconnect patched clients to clear cached data.
   An invalid file, row, or capacity overflow rejects the reload and keeps the
   last working table. A missing optional import is not an error. The WARP
   receiver accepts up to 4,092 bytes, 256 typed item IDs and 224 static name
   and grade entries. With grade colors enabled, each grade uses two of the
   latter slots (legacy and typed). Runtime `setitemcolor` overrides last until
   the next successful reload.

## iRO-style aura costumes

The ten costumes **20549–20558** in `db/re/item_db_equip.yml` use HatEffect IDs
**100–109**, respectively. Their scripts enable the effect while worn in the
Costume Garment slot and remove it on unequip. Reuse these IDs rather than
duplicating the entries in `db/import/`. No extra aura subsystem or SQL is
required.

Select `CostumeAuraReplacement` in WARP, not just its `CostumeAuraNativeEffects`
helper. The complete patch replaces the default level aura and restores it on
unequip. See the client repository's setup guide for the required Lua and
textures. On a Renewal test world, equip and unequip item **20549** (Sea Glow),
then exercise `/aura` (detail) and `/aura2` (visibility).

## Verification before deployment

| Check | Result |
| --- | --- |
| Windows Release/x64 clean builds | Full solution rebuilds passed with the default `PACKETVER=20211103` (175-byte character records, community packets disabled) and with `PACKETVER=20250716` plus `COMMUNITY_EXTENDED_NAMES=1` (279-byte records). The 2025-07-16 stock-width profile also passed an earlier full build. |
| Headless client against a disposable Renewal world | Character creation, selection and relog passed with names at the 23- and 127-byte limits. The player color persisted in SQL and reappeared in EXTN. The server sent two distinct item-ID colors and numeric and legacy grade records. A valid import updated the colors; an invalid import was rejected and the previous table was sent on relog. A test NPC loaded and was renamed by its unique script identifier. |
| MariaDB 10.6.3 | Fresh main and log schemas loaded. The migration statements ran twice on the original schema (the companion-field statements are now in a separate file). A 127-byte multibyte name survived migration; a 128-byte value was rejected before changing name columns. Existing character set, collation, default, comment and unique index were preserved. |
| WARP 2025-07-16 | 14 exports passed, including all 11 item/grade selection orders. All ten aura factories, equipment transitions and stock display options passed native emulation. |

Local in-game testing confirmed custom item colors, custom enchant grade labels
and colors, extended names, and iRO-style costume auras. Player-name color
persistence was verified headlessly; that feature was not part of the in-game
confirmation.

Test on a disposable world with the exact client profile you will distribute.
Check character creation, selection, rename, relog and player-name color
persistence. For extended mode, also exercise NPCs, companions, parties,
guilds, whispers and mail. Test item colors on two different item IDs with
the same display name, and compare graded and ungraded copies of the same
item. Verify costume equip/unequip with the client's stock aura options.

**Before publishing:** This checkout's initial server commit contains
site-specific configuration, including credentials. Do not distribute that
history as the release. Use a clean baseline and rotate credentials if they
have already been exposed. Never copy live configuration into the release.
