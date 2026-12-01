# KPP Nova

[简体中文说明](README.zh-CN.md)

**The 5.16 Kindle UI, reborn on your old Kindle — no flashing, fully reversible.**

KPP Nova runs the modern **5.16 KPP interface** (home screen, library grid,
reader toolbar, status bar) on a **Kindle Paperwhite 3 / Kindle 7** running
firmware **5.12.2.2** — jailbroken.  One tap, forty seconds, no flashing.

## Why this is cool

- 🆕 **New UI on old hardware** — the modern 5.16 Amazon interface (rounded
  cards, book covers, status bar with WiFi/battery, new reader toolbar)
  running on a 2015 e-reader.
- 🔒 **No flashing, no bricks** — nothing is written to system partitions.
  Everything is bind mounts: reboot once and the stock firmware is back,
  byte for byte.
- 📖 **Reader keeps native engine** — pagination, dictionaries, Vocabulary
  Builder, X-Ray all work exactly as before; only the toolbar becomes 5.16
  style (Back / Aa / Go To / Bookmark / Search / More, all functional).
- 🩹 **Self-healing** — a watchdog auto-restarts the status bar and UI if
  they hang; the launcher is fail-safe (if V2 can't start, your stock UI is
  left untouched — no white screens).
- 📦 **One script** — `Start KPP Nova` does everything: mounts, daemons,
  chrome injection, watchers.  Tap it in the library, wait 40 seconds.
- ⚖️ **Legally clean** — no Amazon content in this repo; the extraction
  script pulls the files from *your own* device.

## What you get

| Component | Origin |
|---|---|
| Home, Library grid, Store | 5.16 KPP UI (bind-mounted from user-extracted files) |
| Reader | stock 5.12 Java engine + injected 5.16 top toolbar |
| Settings | stock 5.12 (top-bar ✕ style matches 5.16) |
| Status bar | 5.16 Juno driver + auto-restart health monitor |

## Screenshots

| Home | Reader with 5.16 toolbar |
|---|---|
| ![home](docs/screenshots/home_final_clean.png) | ![reader](docs/screenshots/reader_inputonly.png) |

| Reader TOC / Aa row | Settings |
|---|---|
| ![aa](docs/screenshots/fast_final.png) | ![settings](docs/screenshots/settings_final.png) |


## Install (short version)

1. Jailbreak the Kindle (see kindlemodding wiki), enable SSH (`SSH On`).
2. On a device running 5.16.2.1.1 (or the same device after a temporary
   update), run `device/kpp_extract.sh` — it copies the 5.16 `/app` tree and
   `appmgrd`+`libappmgr` into `/mnt/us/kpp/`.  Copy those two folders to the
   5.12 device's `/mnt/us/kpp/`.
3. Copy `device/` scripts into `/mnt/us/kpp/`, `tools/` binaries into
   `/mnt/us/kpp/` (built with `zig cc -target arm-linux-gnueabi.2.20`, see
   `tools/Makefile`).
4. Tap **Start KPP Nova** in the library.  Done.

`Start_KPPNova.sh` (alias of the engine script `Start_ReactUI.sh`) sub-commands:
(tap) start · `extract` · `stop` · `status`.

## How it works

- `lipcfake.so` (LD_PRELOAD) fakes `appmgrd/activeContext` and serves
  `com.lab126.chromebar/lastChromeConfig` — the chrome-injection protocol the
  5.16 reader uses — gated on which app is foreground.
- `V2_UIWatch.sh` watches the foreground app; when a book opens it restarts
  V2 so the injected reader toolbar is restored, and raises InputOnly
  hotspot windows (`xhotspots`) that replay toolbar taps onto the Java
  reader's own toolbar at fixed coordinates.
- `juno monitor`: checks the status bar every 60 s (only while KPP is
  foreground) and auto-restarts Juno+V2 when the bar hangs (lost geometry).


## Stability

This has run for days on a daily-driver Kindle.  The design is deliberately
conservative, which is where the stability comes from:

- **Nothing touches system partitions** — every change is a bind mount that
  a reboot reverts.  The worst case is always "reboot and tap Start again".
- **Fail-safe launcher** — if the new UI fails to come up, the launcher
  exits *before* hiding the stock UI, so you are never left with a white
  screen.
- **Self-healing status bar** — a monitor checks Juno every minute (only
  while the home screen is foreground) and restarts it if it hangs, which is
  the one crash-like failure observed over weeks of use.
- **Reader untouched** — the book engine is stock 5.12; the toolbar is an
  overlay, so rendering glitches cannot affect reading itself.

That said, this is an unofficial hack running mismatched firmware components:
expect occasional oddities (a stale cover thumbnail, a chrome bar needing a
top-edge tap after a page turn).  None of them corrupt anything — restart
the script and carry on.

Detailed history, protocol dumps and every dead end:
see `STATE.md` and `reports/` in the project repo.

## Known limitations

- The reader toolbar auto-hides on page turns (immersive mode, same as real
  5.16) — tap the top edge to bring it back.
- Settings' inner layout is still 5.12 (its ✕ top bar is 5.16 style).
- The reader is the stock 5.12 Java engine: page-turn animations would
  require KOReader (coexists fine with this setup).

## Legal

No Amazon firmware content is shipped in this repository.  The extraction
script pulls Amazon's own files from the user's own device for their own use.
Do not redistribute the extracted trees.  See `reports/OPEN_SOURCE_NOTES.md`.

## License

MIT — see [`LICENSE`](LICENSE).  The scripts and tools are yours to use,
modify and share.  Amazon firmware files are **not** part of this project
and remain Amazon's property; extract them from your own device.
