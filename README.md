<p align="center">
  <img src="docs/logo.svg" alt="PSCloud" width="200"/>
</p>

<h1 align="center">PSCloud</h1>

<p align="center">
  <b>Back up, share and sync your PS5 game saves, from any browser.</b>
</p>

<p align="center">
  <a href="https://github.com/bc160201983/ps5-cloud-save/releases/latest"><img src="https://img.shields.io/github/v/release/bc160201983/ps5-cloud-save?label=Release&logo=github&color=8b7bff" alt="Latest release"/></a>
  <a href="https://github.com/bc160201983/ps5-cloud-save/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/bc160201983/ps5-cloud-save/build.yml?branch=main&label=Build&logo=githubactions&logoColor=white" alt="Build status"/></a>
  <img src="https://img.shields.io/badge/PS5-jailbroken-4fc3ff?logo=playstation&logoColor=white" alt="For jailbroken PS5"/>
</p>

---

**PSCloud** runs as a single ELF payload on an already-jailbroken PS5 and serves its whole
interface over your home network.

There is nothing to install on your PC or phone. Send `pscloud-dashboard.elf` to the
console, open the PS5's IP address in a browser, and manage your saves from a desktop,
tablet or phone.

## What’s new in 0.34.32

**Development build on `main`.** Version 0.34.32 passed startup and read-only
checks on firmware 14.23. The save editor and cheat workflow were tested with
synthetic saves. The latest tagged dashboard is [0.34.30](https://github.com/bc160201983/ps5-cloud-save/releases/tag/v0.34.30).
The screenshots below show the 0.34.31 redesign with fictional games and profiles.

**Create cheat** turns a reviewed draft into a named shortcut for an offline
save. In **Edit (beta) → Save file**, choose whether to keep the exact numbers
or repeat the changes. For example, going from 1,250 credits to 1,700 can
mean **Set to 1700** or **Add 450**. Starting at 1,490, the two choices
give 1,700 and 1,940 respectively.

Each profile and game has its own **My cheats** list. Load a fresh copy and
choose **Add to draft** to see the old and proposed values before checking.
Creating or reusing a cheat never replaces the original save.

### The Console blue dashboard

**My games** has a cover grid and a compact list. Search by name, profile or
title ID, filter by **No backup** or **Saves only**, and sort by name,
installation, last backup or slot count. Select a game to manage its saves.
On phones, the main navigation stays at the bottom of the screen.

<p align="center">
  <a href="docs/screenshots/library.png"><img src="docs/screenshots/library.png" width="95%" alt="PSCloud game covers with a selected game and its last local backup"/></a>
</p>

**Edit (beta)** opens the save-file editor first. Compare two copies, select
specific matches and review the old and new values side by side. Undo a change
or clear the draft. Checking an edited copy leaves the original in place.
Replacement requires a separate confirmation and stops if the original changed.

**Backups** groups local copies by day. Select a version to check its profile,
size, slot count and destination. **View backup** reveals the actions. A past
upload does not confirm a copy still exists in the cloud. Refresh **Cloud
versions** in the game to check the provider.

<p align="center">
  <a href="docs/screenshots/editor.png"><img src="docs/screenshots/editor.png" width="49%" alt="Two sample copies compared and one proposed change awaiting review"/></a>
  <a href="docs/screenshots/history.png"><img src="docs/screenshots/history.png" width="49%" alt="Backup history with the selected archive and its owner"/></a>
</p>

[Phone layout](docs/screenshots/library-mobile.png) · [Compact list](docs/screenshots/compact.png) · [Game details](docs/screenshots/game.png) · [Storage](docs/screenshots/storage.png) · [Settings](docs/screenshots/settings.png)

---

## ✨ Features

- **Back up on close.** Enable the main switch in Settings and the switch for the
  game. Automatic sync also backs up changes on close. The list shows which rule
  applies, where the latest retained backup lives and when it was made.
- **Back up all games** in one go, or **every night** at the hour you choose. Unchanged saves
  are skipped.
- **Readable save names.** Slots show the PS5's own labels, like "Slot 1 [Auto] A Debt
  Repaid", with each slot's picture.
- **Sync between your PS5s.** Link your profile on each console, then every game shows
  *In sync*, *This PS5 is newer*, *Your other PS5 is newer*, *Both changed*, *Only on this
  PS5* or *Other PS5 not reachable*.
  - **Over your home network**, no cloud needed: *Find on my network*, then sync.
  - **Get the newer save** or **Send to my other PS5** with one button.
  - **Sync this game**, per game: backs it up on close and brings newer progress over
    automatically. Turn it on once and it applies to both consoles.
- **Share saves with anyone.** Export a game's progress as a ZIP and receive one from
  another PS5. Only the progress is shared, and the receiving console keeps its own save keys.
- **Write saves this PS5 does not have yet** *(experimental)*. Missing slots are created the
  way the console creates saves, even when the game is not installed or was never played on
  this profile.
- **Create a save cheat** *(beta)*. Save up to 64 numeric changes together,
  choose an operation per field and reuse them with a matching game version.
  Export a cheat as JSON or import one for the selected game.
- **Reuse edit profiles** *(beta)*. Save verified fields under a name and
  exchange the JSON file with a compatible game version. The editor queues
  proposed changes for review and stops when it cannot identify a unique match.
- **Live editor** *(experimental)*. The existing Live panel stays separate from
  the save-file editor. Freeze remains disabled on the console.
- **Edit an offline save** *(beta)*. Find exact numbers or rounded decimals,
  compare the two latest copies and queue changes. PSCloud updates supported
  checksums and checks the resulting values. Games with encrypted or unfamiliar
  formats may reject edits. Keep a separate backup.
- **Sync compares real save times.** Each slot is compared by the time the game saved it,
  from the PS5's own save list, not by file dates.
- **Your own cloud.** Upload to Nextcloud, ownCloud, Koofr, pCloud, Box, Synology/QNAP and
  other WebDAV services over HTTPS. Each upload's size is checked before it counts, without
  downloading it again; a full download-and-compare check is optional. Choose how many
  versions to keep.
- **Encryption.** Optionally lock everything you upload with your own password (AES-256).
- **USB drives.** Save a game to an exFAT USB drive, copy all backups, and restore from it.
  The same save is never copied twice.
- **Storage you can see.** Everything PSCloud keeps lives in `/data/pscloud`. The Storage
  page shows what uses space, and **Free up space** shows sizes before anything is deleted.
- **Profiles.** Each PS5 profile has its own view: games, uploads and sync links.
- **Restore safeguards.** Keep an independent backup. PSCloud checks game closure,
  mount state and destination identity before replacement. It preserves rollback
  copies and reports skipped and failed slots separately.
- **Firmware 14.23.** The pinned SDK runtime supports startup from 0.34.29 onward.
  See [Status](#-status) for the checks actually performed.

---

## 🚀 Getting started

For the 0.34.32 development build, open a successful [Build PSCloud payloads
run on main](https://github.com/bc160201983/ps5-cloud-save/actions/workflows/build.yml?query=branch%3Amain)
and download the **pscloud-dashboard** artifact. Extract the ZIP, check
`VERSION` and use its ELF in step 3. For tagged releases, follow the steps below.

1. Start with a compatible PS5 that can already run ELF applications.
2. **Download** `pscloud-dashboard.elf` from the [latest release](https://github.com/bc160201983/ps5-cloud-save/releases/latest).
3. **Send it** to the console's ELF loader, for example with
   `python tools/send_payload.py <PS5-IP> pscloud-dashboard.elf`, or your usual payload sender.
4. **Open** `http://<PS5-IP>:8082` in a browser on the same network.
5. In **Settings**, optionally connect your cloud. Since 0.34.28 the trusted certificate
   bundle (`/data/pscloud/ca.pem`) is written automatically when it is missing.

**Updates** in Settings checks GitHub for the newest
published release (once a day, or with **Check for updates**). **Download** gets the
dashboard and accepts it only when its SHA-256 matches the release's `SHA256SUMS.txt`;
**Install now** sends it to the ELF loader on the PS5 (port 9021), and the new version takes
over. Without a running ELF loader, use **Save to PC** and send it yourself; every download is
also kept as `/data/pscloud/pscloud-dashboard.elf` for an autoloader. You can also still send
a new ELF from a PC at any time; your settings are kept.

**Start with the console:** add the ELF to your autoloader, for example ProsperoMgr →
Payloads, then Settings → Autoloader.

---

## 🔁 Syncing two PS5s

1. Open the other-console settings on each PS5. In 0.34.32, go to **Settings →
   Other consoles**. Choose **Find on my network**, then **Add**. You can also
   type the other console's IP.
2. Under **Link with your other PS5**, pick the matching profile.
3. Open a game. The banner tells you which console is newer.
4. Use **Get the newer save** or **Send to my other PS5**, or switch on **Sync this game**.

To let your other PS5 replace saves here without you confirming, turn on **Allow my other
PS5 to update saves on this PS5**. A rollback copy is still kept.

---

## 🧪 Status

| Version or feature | Verification |
|---|---|
| **14.23 with 0.34.32** | The dashboard replaced 0.34.31 and served the expected interface. Read-only checks confirmed profile paging, slot counts, backup history and the cheat library revision. Slot lists, preferences, archive names and recorded checksums stayed unchanged. Writing cheats, editing saves, restoring and loading an edited save in-game remain unverified on this firmware. |
| **0.34.32 host checks** | 60 selected host tests and 27 JavaScript tests passed. Browser tests with synthetic saves covered creation, reload, import, export, draft review, checking and undo. The source files and the exported two-field cheat matched the originals byte for byte. |
| **14.23 with 0.34.31 (private build)** | The dashboard replaced 0.34.30 and served the exact interface embedded in the build. Read-only checks confirmed profile paging and slot counts. The slot lists, preferences, backup filenames and recorded checksums matched before and after startup. |
| **0.34.31 host checks** | All 58 selected host tests and 19 JavaScript tests passed. Editing, checking a draft, rejecting a stale copy and replacing a save were tested with synthetic data only. No console save was edited or restored. |
| **Tested on consoles (7.00 and 11.40)** | Backups and uploads; game-close backup; sharing between 7.00 and 11.40 (Marvel's Wolverine loaded in-game); readable save names; storage view; finding the other PS5 on the network |
| **Tested on consoles, in parts** | Creating a save container and adding a slot to the PS5's save list (test payloads on 7.00 and 11.40); game keystones are identical across consoles |
| **Tested only by automated tests** | A full sync or send between two consoles; per-slot save-time comparison; creating missing slots and writing saves of games not installed or never played (system menu and in-game loading not yet checked); changing values in a save (Edit tab); size-only upload check; encryption against a real cloud; USB drives; nightly backup; behaviour in rest mode |
| **14.23 with 0.34.30** | The rebuilt dashboard started and preserved the existing preferences and slot list. A manual compact backup added a local archive reporting eight slots, retained earlier copies and logged unchanged originals. Browser checks covered search, profile-specific game details and the library and history layouts at desktop and phone widths. |
| **14.23 with 0.34.29** | Startup, save listing across profiles and the distinction between a running and a closed game were observed. The log and queue recorded a compact backup. |
| **14.23 still unverified** | Independent verification of archive contents, restore, in-game load and subsequent save and reload, automatic backup on close, cloud upload, sharing and two-console sync. Keep an independent backup. |
| **0.34.30 host checks** | [228 Linux tests passed](https://github.com/bc160201983/ps5-cloud-save/actions/runs/52101504125). Coverage includes profile paging, missing app metadata, game exit and relaunch, slot creation rollback, incomplete sync and partial restores. The 13.60 reports still need testing on affected consoles. |
| **Unsupported data** | PS4 saves, trophies and official playtime. [Scope of the 11.40 to 7.00 restore test and integration notes](docs/compatibility.md). |

Each release in the [changelog](CHANGELOG.md) lists exactly what was verified on a console.

| Live editor extension | Verification |
|---|---|
| Named values, batch edits, increase/decrease and freeze | Implemented with host memory-file and HTTP fixtures. Freeze is turned off on the console since 0.34.11 after crashes on 11.40 |
| Portable save profiles, comparison filters and retained Live signatures (0.34.0) | Implemented with synthetic-save, memory-file and HTTP tests; built by GitHub Actions; PS5 in-game verification pending |

The **Live** panel is available separately under **Edit (beta)**. Its results
depend on the running game session. The offline preview uses fictional save
files and cannot connect to a running game.

### Editing a save file in 0.34.32

1. Make an independent backup. Verify the profile and game, open **Edit (beta)**
   and choose **Load current save** after the game finishes saving.
2. Select a slot and number type, enter the current value and choose **Find**.
   After a change in the game, let it save and select **Load again**. Enter the
   new value and choose **Narrow**, or use **Compare** to see what changed.
3. Choose only fields you recognize. **Set to**, **Add** and **Subtract** use
   the loaded value. **Add to draft** shows the result for review.
4. To reuse the draft, choose **Create cheat**, enter a name and choose
   **Set exact values**, **Repeat changes** or **Choose per field**. Select
   **Save cheat**. To remember only the field locations, use **Save these
   fields as a profile**.
5. On a new copy, open **My cheats** and choose **Add to draft**. Review
   every match. A missing or ambiguous match cancels the whole addition.
6. Close the game and select **Check edited copy**. Verify the profile, title ID
   and draft before confirming **Replace my save**. A rollback copy is kept.
   If the save or slot list changed, reload the current save and start again.

The editor holds up to two copies in the browser. **Clear copies** discards
the draft and loaded copies. Saved cheats remain in the library. See the
[dashboard guide](ps5/DASHBOARD.md#create-and-reuse-a-cheat) for
search limits, version checks and recovery precautions.

---

## 📁 Where PSCloud keeps files

Everything is in `/data/pscloud/` on the PS5. Your own saves in `/user/home/<profile>/` are
only read, except when you choose Restore or Replace. Creating a missing slot also adds one
row to the PS5's save list (a copy is kept first). See
[docs/where-files-live.md](docs/where-files-live.md) for every folder and what is kept
automatically.

---

## 🔒 Privacy and safety

- The dashboard has **no password**. Anyone on your home network can open it, so never expose
  ports 8082 or 8083 to the internet.
- Cloud transfers use **HTTPS**, and your cloud password and encryption password stay on the
  PS5.
- Another PS5 on your network can only **read** PSCloud's own backups. It can ask this PS5
  to fetch a newer save, but this PS5 replaces a save only if you allowed it.

---

## ❓ FAQ

**Does it work without a cloud account?**
Yes. Backups, USB, sharing and syncing two PS5s on your network all work without one.

**Will it work with my game?**
Sharing and syncing work for PS5 games in general. Some games tie saves to an account or
region, so always check the game after replacing a save. A rollback copy is kept. PS4 game
saves are not supported yet.

**Can I use Dropbox, Google Drive or an SMB share?**
Not yet. Any WebDAV service works today, and most NAS boxes offer WebDAV.

**Does an older standalone recovery configuration still work?**
The separate 11.40 recovery tool now requires the verified destination’s
`TARGET_SFO_SHA256`. See the [standalone guide](ps5/RESTORE_TEST.md). There
is no change to dashboard configuration.

**Where is a game that backed up successfully?**
Choose **All profiles** in the top right, clear search, then check **Saves only**.
Search by the save’s title ID if it lacks a recognizable name. **Backups** also
shows retained archives independently of the current game library. Opening one
shows the owner and offers **Manage saves** when that profile still has the game.

**Something went wrong. Where do I look?**
Open **Activity** in the dashboard, which is the log from `/data/pscloud/pscloud.log`.

---

## 🛠️ Building

The payloads are built by GitHub Actions with the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk);
see `.github/workflows/build.yml`. Both payload build jobs install the upstream SDK runtime
from pinned revision `6dfb63e80473652badecb1bbe56897a884fd0733` (14.23 support), with its
source archive verified by SHA-256. The packaged SDK and TLS libraries remain pinned too.
Local payload builds need that runtime or a later SDK with 14.23 support; the older packaged
SDK alone cannot start PSCloud on 14.23. Host tests run with `make test` (Linux, `libcurl`,
`libcrypto`). A local design preview runs with `python tools/preview_dashboard.py` (add
`--demo` for the made-up demo games used in the screenshots).

---

## 📜 Changelog

See [CHANGELOG.md](CHANGELOG.md).
