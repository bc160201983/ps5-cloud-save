# PSCloud dashboard 0.34.30

Open the dashboard on your private network at `http://<PS5-IP>:8082` after
starting the matching ELF. The application includes the certificate bundle.
Keep the version file, dashboard and backup guide from the same release.

## Find a save

1. In **My games**, select **All profiles** or the profile that owns the save.
2. Search for a name or title ID. **Saves only** includes uninstalled games
   and games whose installation metadata cannot be found. Use **Edit display
   name** inside a game to set a local label for that title on this PS5.
3. Open a row to load all its slots. Confirm the displayed owner and title ID
   every time you choose a destination. A display name never determines which
   save gets written.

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

## Restore and sync

- Keep an independent backup. Close all games. Verify the original profile,
  title, slot and version. PSCloud refuses replacement if it cannot confirm
  game closure, mount state or destination identity. An interrupted operation
  can leave recovery records. Preserve them and the original saves.
- The receiver checks a shared archive before writing. Creating missing slots
  requires a verified save-database snapshot before mutation. Skipping missing
  slots is a separate choice. Review the written, skipped and failed lists.
  A partial restore leaves sync incomplete.
- For network sync use 0.34.30 on both consoles. Automatic replacement needs
  a fresh verified archive and a complete comparison of up to 128 slots. A
  dated copy requires an explicit choice and may be older. Choosing it does
  not mark the two consoles current.
- Avoid power interruption and keep the game closed through the entire
  operation. Check Activity if a step stalls. Verify progress in-game before
  treating a restore as successful.

## Firmware, updates and privacy

Dashboard startup on 14.23 was verified with 0.34.29. A local compact backup
appeared in the queue with a log entry reporting unchanged originals. Restore
and in-game loading remain unverified on that firmware. Host simulations of
13.60 do not establish console compatibility.

Use **Settings → Updates** to check GitHub. The updater compares the ELF with
`SHA256SUMS.txt`. Automatic checks can be disabled for offline use. Do not
expose the dashboard port outside your LAN. Do not post credentials, browser
sessions, raw activity logs or real saves publicly.

[Release notes](https://github.com/bc160201983/ps5-cloud-save/releases/tag/v0.34.30)
· [Test scope](https://github.com/bc160201983/ps5-cloud-save/blob/main/docs/compatibility.md)
