# Legal & Distribution Notes

## The problem

ReactUI on K7 runs **Amazon's own 5.16 KPP binaries** (KPPMainAppV2,
JunoStatusBarDriver, appmgrd, the React bundles, icons) on a 5.12 device by
bind-mounting them.  Those files are Amazon copyrighted software; they must
never be committed to an open-source repository.

## The solution: extract from the user's own device

Everything Amazon-owned is pulled from the user's device **after** they update
it to 5.16.2.1.1 — the exact version their own Kindle has.  Nothing is shipped.

1. User updates their Kindle 7 / PW3 to firmware 5.16.2.1.1 (Amazon's official
   update, or via the standard update file).
2. User runs `device/kpp_extract.sh` (from this repo) on the device.  It copies
   `/app` and the two window-manager binaries into `/mnt/us/kpp/` — staying on
   their device.
3. `device/ReactUI_V2_16.sh` then works exactly as on the developer's device.

The repository therefore contains only:

- our own scripts (sh), tools (C), and configs (JSON)
- two self-built helpers: `lipcfake.so` (openlipc interposer, MIT-able) and
  small X11 utilities — all original code
- no `.hbc`, no `.so`, no Amazon binaries, no firmware images

## What the config JSONs contain

`device/reader_chrome_516.json` is a UI layout description captured from the
running system (button ids, icon names, labels).  It is functionally a
configuration file describing Amazon's UI API, not Amazon source code or
assets; the icons it references are loaded from the user's own extracted
`/app/KPPMainApp/res/KPPUIChrome/` at runtime.  If you prefer to be strict,
regenerate it on-device with the QEMU capture method documented in
`reports/QEMU_capture_payload.md` instead of committing it.

## What still must NOT be committed

- anything under `extract/` (5.13.7/5.16/5.20 rootfs dumps)
- anything under `~/kindle-backups/` (firmware images, extracted trees)
- `KindleTool` — keep it as a git submodule or build dependency (it is an
  existing open-source project, fine to link, do not vendor its release
  binaries)
- `.sdr`, screenshots containing Amazon UI art where avoidable

## Before publishing, run

```sh
# 1. no firmware content in the repo
find . -name '*.hbc' -o -name '*.azw3' -o -name '*.bin' -o -name 'rootfs*'
# 2. no large binaries
find . -size +1M -not -path './.git/*'
# 3. scripts don't embed firmware blobs
grep -rl "BM?\|GIF8\|PNG" device/ tools/ --include='*.sh' --include='*.c'
```

## Suggested repo layout for publishing

```
kindle-reactui/
  README.md                  install guide (extract-first flow)
  device/                    all .sh scripts + reader_chrome JSONs
  tools/                     C sources + build instructions (zig cc)
  docs/                      STATE.md highlights, architecture write-up
  NOT-SHIPPED.md             this file's content, explaining why
```
