# KPP Nova

[简体中文说明](README.zh-CN.md)

**The 5.16 Kindle UI, reborn on your Kindle 7 — no flashing, fully reversible.**

KPP Nova runs the modern **5.16 KPP interface** (home screen, library grid,
reader toolbar, status bar) on a **Kindle 7** (7th generation, 2014, board
`wario`) running firmware **5.12.2.2** — jailbroken.  One tap, forty seconds,
no flashing.

**In short: a new system UI for your old Kindle.**  (关键词：old Kindle /
旧 Kindle、Kindle 7 新界面、Kindle 5.12 升级到 5.16、免刷机改界面、
no flashing, reversible UI mod.)

## Why this is cool

- 🆕 **New UI on old hardware** — the modern 5.16 Amazon interface (rounded
  cards, book covers, status bar with WiFi/battery, new reader toolbar)
  running on a 2014 e-reader.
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
| ![home](docs/screenshots/home.png) | ![reader](docs/screenshots/reader_inputonly.png) |

| Reader TOC / Aa row | Settings |
|---|---|
| ![aa](docs/screenshots/fast_final.png) | ![settings](docs/screenshots/settings_final.png) |

## Install

Three stages.  Stage 1 and 2 are one-time; stage 3 is what you do every day.

| Stage | What | Time |
|---|---|---|
| 0 | Turn SSH on with our bundled kit (no packages to install) | ~3 min |
| 1 | Get the 5.16 files (recommended: a virtual machine, not a real device) | ~10 min |
| 2 | Copy files + scripts onto the Kindle 7 | ~5 min |
| 3 | Tap **Start KPP Nova** | 40 s |

### What you need

- A **jailbroken Kindle 7** on firmware **5.12.2.2**.
  SSH is *not* a prerequisite: the Kindle 7 has no KUAL / MRPI / USBNetwork,
  and installing third-party packages on it is a pain — so this repo ships
  its own SSH kit (`ssh_kit/`, a static dropbear).  See **Stage 0**.
- A computer with `git`, `python3.10+`, a C compiler and `zig` (for the ARM
  tools) — or an AI agent that can install them (see below).
- A source of **5.16.2.1.1** files.  Pick one:
  - **Recommended: the [eink-emulator](https://github.com/katadelos/eink-emulator)**
    virtual machine.  It runs real 5.16 firmware in QEMU, so you never touch
    your Kindle to get the files.  The Kindle 7 and Paperwhite 3 share the
    i.MX6 `wario` platform, so the extracted binaries run on your Kindle 7.
  - Or a real Kindle temporarily updated to 5.16.2.1.1 (yours or a
    friend's) — run the same extraction script there.

### Stage 0 — turn SSH on (once, no packages)

The Kindle 7 can't easily take KUAL, MRPI or USBNetwork, so we ship our own
minimal server in [`ssh_kit/`](ssh_kit/): a **static dropbear** (571 KB,
key-only auth, port 22 over Wi-Fi) that lives entirely on `/mnt/us` and is
started by tapping a card in the library.  Nothing touches the rootfs.

```sh
# 1. plug the Kindle in over USB — it mounts like a normal USB drive
cp -r ssh_kit /media/Kindle/                 # -> /mnt/us/ssh_kit/

# 2. put the On/Off cards into the library (scriptlets live in documents/)
cp ssh_kit/K7_SSH_On.sh ssh_kit/K7_SSH_Off.sh /media/Kindle/documents/

# 3. make YOUR key — the kit deliberately ships only a template
ssh-keygen -t ed25519 -f ~/.ssh/kindle7
cp ssh_kit/authorized_keys.example /media/Kindle/ssh_kit/authorized_keys
cat ~/.ssh/kindle7.pub >> /media/Kindle/ssh_kit/authorized_keys
```

(The mount point differs by OS: `/media/Kindle` on Linux,
`/Volumes/Kindle` on macOS, `E:\` on Windows.)

4. Eject the Kindle cleanly, connect it to Wi-Fi, open the library and tap
   **K7 SSH On**.  The card (or `device/SSH_On.sh`) prints the IP on screen.
5. Connect from the computer:

   ```sh
   ssh -i ~/.ssh/kindle7 root@<kindle-ip>
   ```

Status and logs: `/mnt/us/ssh_kit/status.txt`, `dropbear.log`.
Troubleshooting: [`ssh_kit/README.md`](ssh_kit/README.md).

### Stage 1 — get the 5.16 files (once)

With the emulator (no 5.16 device needed):

```sh
git clone https://github.com/katadelos/eink-emulator
cd eink-emulator
./eink create kpp516 --model kindle-paperwhite-3 --profile production \
    --firmware 5.16.2.1.1      # downloads the firmware and builds QEMU
./eink run kpp516              # boots the VM; SSH is on port 2222
```

Then, from another terminal, put the extraction script in the VM and run it:

```sh
ssh -i build/ssh/id_ed25519 -p 2222 root@127.0.0.1
# inside the VM:
sh kpp_extract.sh              # writes /mnt/us/kpp/app16 + /mnt/us/kpp/appmgr516
exit
# back on the host: pull the two folders out
scp -r -i build/ssh/id_ed25519 -P 2222 \
    root@127.0.0.1:/mnt/us/kpp/app16      ./app16
scp -r -i build/ssh/id_ed25519 -P 2222 \
    root@127.0.0.1:/mnt/us/kpp/appmgr516  ./appmgr516
```

You now have `app16/` (the whole 5.16 `/app` tree) and `appmgr516/`
(`appmgrd` + `libappmgr`, the 5.16 window manager).

> Using a real 5.16 Kindle instead?  Copy `device/kpp_extract.sh` to it,
> run `sh kpp_extract.sh`, then USB-copy the two folders off.

### Stage 2 — deploy to the Kindle 7 (once)

(SSH from Stage 0 must be up.)

```sh
# 1. the 5.16 runtime
scp -r app16 appmgr516      root@<kindle-ip>:/mnt/us/kpp/

# 2. build the ARM helper tools (zig target: arm, glibc 2.20)
cd tools && make            # produces lipcfake.so, xhotspots, xmap, ...

# 3. scripts + tools
scp device/*.sh tools/*.so tools/x* tools/sendevt \
     root@<kindle-ip>:/mnt/us/kpp/
#    (keep the built binaries in /mnt/us/kpp/, same folder as the scripts)

# 4. the card you tap in the library
scp device/Start_KPPNova.sh  root@<kindle-ip>:/mnt/us/documents/
```

If anything is missing, `Start_KPPNova.sh status` tells you what.

### Stage 3 — launch

Tap **Start KPP Nova** in the library, or over SSH:

```sh
sh /mnt/us/kpp/Start_KPPNova.sh
```

Wait ~40 seconds; the home screen switches to the 5.16 UI.  Sub-commands:

| Command | Effect |
|---|---|
| (tap / no args) | start everything |
| `extract` | build `app16`/`appmgr516` from *this* device (only if it runs 5.16) |
| `stop` | stop V2 / Juno / watchers and unmount |
| `status` | show what is running |

**Rebooting loses every mount** — that's the safety net.  Tap the card again
and everything comes back.

## Let your AI agent do stages 1–2

If you have an AI coding agent (Claude Code, OpenCode, Codex, …), paste this
prompt — it will build the toolchain, spin up the VM, extract the files and
deploy them:

```text
Deploy KPP Nova on my Kindle 7.

Repo: https://github.com/Daniel-0429/kpp-nova
Device: Kindle 7 (7th gen, wario), firmware 5.12.2.2, jailbroken.
        SSH comes from this repo's ssh_kit (see step 0), not from KUAL.

Hard rules:
- NEVER write to any system partition. Everything goes under /mnt/us/kpp/
  and is mounted with bind mounts only.
- NEVER redistribute Amazon firmware files; extract them locally and keep
  them out of any repo/commit.
- If something fails, stop and ask me instead of improvising.

Steps:
0. Give me SSH: the Kindle 7 has no KUAL/MRPI/USBNetwork, so copy the
   bundled `ssh_kit/` to the device over USB, generate an ed25519 key on my
   computer, write the public key into `ssh_kit/authorized_keys`, put the two
   scriptlets in `documents/`, have the user tap "K7 SSH On", then connect
   with `ssh -i <key> root@<ip>`.
1. Clone the repo. Install host deps: git, python3.10+, make, a C compiler,
   zig, e2fsprogs, openssh-client, zstd, KindleTool.
2. Create the 5.16 source VM with
   https://github.com/katadelos/eink-emulator:
     git clone https://github.com/katadelos/eink-emulator && cd eink-emulator
     ./eink create kpp516 --model kindle-paperwhite-3 --profile production \
         --firmware 5.16.2.1.1
     ./eink run kpp516
   SSH: ssh -i build/ssh/id_ed25519 -p 2222 root@127.0.0.1
3. Copy device/kpp_extract.sh into the VM, run it there, then scp out
   /mnt/us/kpp/app16 and /mnt/us/kpp/appmgr516.
4. Build the ARM tools: cd tools && make
5. scp device/*.sh, the built tools, app16/ and appmgr516/ into
   <KINDLE>:/mnt/us/kpp/, and device/Start_KPPNova.sh into
   <KINDLE>:/mnt/us/documents/.
6. Run sh /mnt/us/kpp/Start_KPPNova.sh on the Kindle, wait 40 s, then verify:
   `status` output, and a screenshot / `lipc-get-prop com.lab126.appmgrd
   activeApp` showing com.lab126.KPPMainApp.
7. Report what worked, what didn't, and the exact recovery command
   (sh /mnt/us/kpp/Start_KPPNova.sh stop, or a reboot).
```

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
script pulls Amazon's own files from your own device (or your own VM) for
your own use.  Do not redistribute the extracted trees.  See
`reports/OPEN_SOURCE_NOTES.md`.

## License

MIT — see [`LICENSE`](LICENSE).  The scripts and tools are yours to use,
modify and share.  Amazon firmware files are **not** part of this project
and remain Amazon's property; extract them from your own device.

## Credits

- Dropbear SSH — the static server in [`ssh_kit/`](ssh_kit/) (see
  [`ssh_kit/DROPBEAR_NOTICE.md`](ssh_kit/DROPBEAR_NOTICE.md))
- [eink-emulator](https://github.com/katadelos/eink-emulator) — QEMU-based
  Kindle firmware emulator; makes getting the 5.16 files painless
- KOReader community (e-ink refresh research)
- kindlemodding wiki (jailbreak & development docs)
- [KindleTool](https://github.com/NiLuJe/KindleTool) (firmware unpacking)
