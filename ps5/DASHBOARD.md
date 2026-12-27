# PSCloud dashboard 0.34.32

**Test scope.** Version 0.34.32 passed startup and read-only checks on
firmware 14.23. Cheat creation, import, export and save editing have been
tested with synthetic saves only. Keep an independent backup.

Open the dashboard on your private network at `http://<PS5-IP>:8082` after
starting the matching ELF. The application includes the certificate bundle.
Keep the version file, dashboard and backup guide from the same release.

## Find a save

1. In **My games**, select **All profiles** or the profile that owns the save.
2. Search for a name or title ID. **Saves only** includes uninstalled games
   and games whose installation metadata cannot be found. Use **Edit display
   name** inside a game to set a local label for that title on this PS5.
3. Choose **Cover view** or **Compact list**. Open a game to load its
   slots. Confirm the displayed owner and title ID every time you choose a
   destination. A display name never determines which save gets written.

## Make and check a backup

Close the game, select the game in the dashboard, confirm **Game closed**
and choose **Back up now**. A local copy is created first. Identical saves
may reuse an existing archive. PSCloud uses compact backups on 14.23.

**Backups** lists retained copies on the PS5. Choose a date and press
**View backup** to download a checked copy, copy to connected USB storage,
upload or open the restore confirmation. A previous upload does not guarantee
that a remote copy still exists. Use **Cloud versions** within the game to
check the provider. The setting to keep only the latest uploaded copy can
reduce the history shown here. Pending copies remain on the PS5.

For automatic backup, enable backup on close in **Settings** and in the
game. Automatic sync can also enable backup on close. A game can temporarily
unmount a save while running. Wait for closure and stable saves. If the status
looks wrong, check **Activity**, refresh the game list and retain the originals.
Do not force a replacement. The dashboard reports unknown game state separately.

## Edit a save file (beta)

Make and verify an independent backup first. Editing is for offline games.
A successful check confirms that PSCloud can stage the copy. The game can
still reject a save in an unsupported format.

1. Confirm the game, profile and title ID. Choose **Edit save** from the
   library or **Edit (beta) → Save file** from the game page.
2. Wait for the game to finish saving, then choose **Load current save**.
   Choose a slot and number type. Enter a value you recognize and choose
   **Find**. Choose **Rounded decimals** only when the game displays a
   rounded whole number. Encrypted files are unsupported.
3. Change one thing in the game and let it save. Choose **Load again**.
   Enter the new value and choose **Narrow**, or choose **Compare** to
   find changed, increased, decreased or unchanged values. Comparison uses
   matching slots and files of the same size in the two latest copies.
4. Filter matches by file, field, offset or type. A search retains at most
   5,000 results. For a capped search, choose **New search** and a narrower
   slot or type. Select only fields you can identify. Choose **Set to**,
   **Add** or **Subtract** and select **Add to draft**. Arithmetic uses the
   value in the loaded copy. Review each old and proposed value. To reuse
   this draft, follow [Create and reuse a cheat](#create-and-reuse-a-cheat).
5. Close the game. Select **Check edited copy**. Review the profile, title
   and changes, then decide whether to confirm **Replace my save**. A check
   alone leaves the original untouched. If the save changed, load the latest
   copy and start over. Editing cannot create, skip or remap slots.
6. After a confirmed replacement, check your progress in the game. Keep
   the rollback copy until you have verified a save and reload. If the
   outcome is uncertain, keep the game closed and check **Activity** first.

**Undo** reverses the last change to the draft. **Clear copies** discards
both loaded copies and the draft from the browser. Changing the draft or
leaving the editor invalidates the check. The console also verifies the
original profile, game version, slot list and save contents again before
replacement. If closure or destination identity is unknown, the operation stops.

## Create and reuse a cheat

A cheat saves a set of numeric changes for an offline game. Start with a
draft from the save editor. Keep only fields you recognize in the draft.

1. In **Review changes**, select **Create cheat** and enter a name. The
   form shows the profile, title ID, game version and each operation.
2. Choose **Set exact values** to keep the proposed numbers, **Repeat
   changes** to repeat the increases and decreases, or **Choose per field**
   to mix the two in a multi-field cheat. Check the amounts before saving.
3. Select **Save cheat** to store the rules in **My cheats**. This leaves
   the draft and the game save unchanged. A name must be unique for that
   profile, game and version.
4. To use it later, load a fresh copy, open **My cheats** and choose
   **Add to draft**. Check the actual values in **Review changes**. **Undo**
   removes the whole addition in one step. Checking and replacing a save
   still require the separate steps above.

| Draft | Reuse setting | Starting from 1,490 |
|---|---|---|
| 1,250 → 1,700 | Set exact values | 1,700 |
| 1,250 → 1,700 | Repeat changes | 1,940 (+450) |

PSCloud checks the title, version, slot, file and surrounding bytes each
time. It skips exact targets already reached. A missing or ambiguous field,
an overlap, a conflict with another draft change or a number outside its
range stops the whole addition. If the matching information is too weak,
find the field again or use a one-time draft. Games may reject unfamiliar
save formats even when the check passes. Encrypted game data is unsupported.

**My cheats** holds up to 100 cheats or 64 KiB per game and profile, with
1–64 fields per cheat. Select **Field and options** or **Fields and options**
to inspect the rules, **Export** a JSON file or **Delete** a cheat. An export
includes slot and file names and small sections of nearby save data. Treat
it as private. **Import cheat** accepts a PSCloud cheat for this game after
confirmation. Review it before use. If another browser updates the list,
review the reloaded library before saving again.

**Save these fields as a profile** remembers the locations for a new
amount each time. Cheat files and profile files are separate formats.

## Restore and sync

- Keep an independent backup. Close all games. Verify the original profile,
  title, slot and version. PSCloud refuses replacement if it cannot confirm
  game closure, mount state or destination identity. An interrupted operation
  can leave recovery records. Preserve them and the original saves.
- The receiver checks a shared archive before writing. Creating missing slots
  requires a verified save-database snapshot before mutation. Skipping missing
  slots is a separate choice. Review the written, skipped and failed lists.
  A partial restore leaves sync incomplete.
- Use matching releases for network sync. Automatic replacement needs
  a fresh verified archive and a complete comparison of up to 128 slots. A
  dated copy requires an explicit choice and may be older. Choosing it does
  not mark the two consoles current.
- Avoid power interruption and keep the game closed through the entire
  operation. Check Activity if a step stalls. Verify progress in-game before
  treating a restore as successful.

## Firmware, updates and privacy

On firmware 14.23, version 0.34.32 replaced 0.34.31 and served the expected
interface. The cheat library and its revision were readable. Slot lists,
preferences, archive names and recorded checksums matched after the update.
The compact backup test was performed on 0.34.30. Writing cheats, editing
saves, restoring and in-game loading remain unverified on this firmware.
Host simulations of 13.60 do not establish console compatibility.

Open **Settings → Updates & startup** to check GitHub. The updater compares
the ELF with `SHA256SUMS.txt`. Automatic checks can be disabled for offline use. Do not
expose the dashboard port outside your LAN. Do not post credentials, browser
sessions, raw activity logs or real saves publicly.

[Published 0.34.30 release notes](https://github.com/bc160201983/ps5-cloud-save/releases/tag/v0.34.30)
· [Test scope](https://github.com/bc160201983/ps5-cloud-save/blob/main/docs/compatibility.md)
