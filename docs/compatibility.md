# Console test scope and integration

## What was confirmed

On 10 October 2026 a user reported that a **Marvel’s Wolverine** save shared
by PSCloud 0.13.0 from firmware **11.40** to firmware **7.00** was restored
and loaded in the game. See the [0.13.0 notes](../CHANGELOG.md#version-0130--universal-game-data-sharing-options-host-tested-only)
and [issue #7](https://github.com/bc160201983/ps5-cloud-save/issues/7).

The report does not identify console models, the game build or region, the
source and destination accounts or whether the player saved again, quit and
reloaded. Those details remain unknown. The separate Crash test in the same
entry stopped after checking a temporary copy. Neither result establishes
that another title, build, region or account combination will load.

A repeatable report should record both firmware and game versions, hardware
models, title IDs, region, whether the profiles match and the PSCloud version.
Check the source progress at a recognizable point. Keep an independent backup
on the destination. Record staging, restore, first launch and a subsequent
save, quit and reload as separate outcomes. Omit account IDs, credentials,
real save files and personal logs from public reports.

## What an integration can use

The dashboard runs on a PS5 already capable of running the PSCloud ELF.
A transfer between consoles needs that environment on **both** consoles.
There is no supported PSCloud installation or restore path on a stock retail
PS5. PS4-format saves are outside the tested and supported scope.

Windows and Linux can use the browser dashboard and its export and import
controls. The dashboard HTTP routes are internal and may change between
releases. This repository does not publish a stable, authorized third-party
connector API. Keep the HTTP dashboard on a private network. Do not expose
it to the internet or share an active browser session.

Local backup, history and sharing do not require a PSCloud account or a
hosted PSCloud service. Self-hosted WebDAV is optional. A new installation
checks GitHub for releases by default. To keep use local, disable automatic
checks under **Settings → Updates**, keep cloud providers disconnected and
use only trusted LAN peers. An offline setup can transfer the prebuilt ELF
from another machine. Building from source in CI downloads the toolchain,
libraries and pinned SDK runtime.

## Data boundaries and licensing

PSCloud covers PS5 game saves. It does not restore system trophy records or
official playtime counters. [PlayStation’s backup guide](https://www.playstation.com/en-us/support/hardware/back-up-ps5-data-USB/)
describes trophy synchronization separately from console backups. A save
archive cannot be used as evidence that trophies or playtime are protected.

No project-wide license file or explicit license grant for distribution,
self-hosting or integrating a connector was found in the 0.34.30 source tree.
Ask the maintainers for terms before relying on redistribution or integration
rights. Dependencies have their own license terms.
