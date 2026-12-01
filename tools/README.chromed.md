# chromed -- event-driven chrome restorer (K7 hybrid UI)

`tools/chromed.c` is a small daemon that restores the KPP chrome
(`kppTopChrome` / `kppBottomChrome`) when the stock reader
(`com.lab126.booklet.reader`) exits back to the Java home. It replaces the
2s shell watchdog: it is event-driven (blocking on the lipc event stream),
fires the restore script exactly once per reader->home transition, and does
not spin.

## Build

```sh
zig cc -target arm-linux-gnueabi.2.20 -O2 -Wall -Wextra \
       -I tools/include \
       -o chromed tools/chromed.c -llipc
```

- `openlipc.h` comes from `tools/include`.
- `-llipc` is **not** checked into `tools/xlib` (only X libs are there); link
  against the device's `/usr/lib/liblipc.so`. Copy it out of the device or use
  a sysroot: `-L <sysroot>/usr/lib`. If zig cc's glibc 2.20 target complains
  about the .so, link dynamically and ship it alongside (`LD_LIBRARY_PATH` or
  `/mnt/us/kpp/lib`).

## Run

```sh
# default script: /mnt/us/kpp/restore-chrome.sh
/mnt/us/kpp/chromed &

# or explicit script path:
/mnt/us/kpp/chromed /mnt/us/kpp/restore-chrome.sh &
```

Log: `/mnt/us/kpp/chromed.log`

## What it watches

- **Event source**: `com.lab126.appmgrd`, subscribed to all events (`:*`)
  via the blocking `lipc-wait-event -s 0 com.lab126.appmgrd:*` binary,
  read with `popen()` — still fully event-driven, no polling loop, and it
  avoids the openlipc subscription-callback path (the 5.12 `openlipc.h`
  exposes `LipcSubscribeExt`/`LipcSetEventCallback` but **no dispatch
  function or fd accessor**, so there is no way to drive callbacks from our
  own code; the wait-event binary is the reliable route).
- **Direct properties** (openlipc): `com.lab126.winmgr:chromeState` is read
  before restoring — the script only runs if chrome is actually lowered (0),
  which is also used as a framework-liveness check.

## Transition logic

Tracks the foreground app id from event string params. Fires the restore
script once when the active app changes *from* `com.lab126.booklet.reader`
to anything else, and `chromeState == 0`. A 3s cooldown suppresses
duplicate fires (e.g. rapid app switches during teardown).

## ASSUMPTIONS — verify on 5.12.2.2 before trusting

Event names below are known-good on other 5.x builds but **not verified on
5.12.2.2**. Probe commands (run on device):

```sh
# Enumerate events from appmgrd while opening/exiting the reader:
lipc-wait-event -s 0 -t 60 com.lab126.appmgrd:*

# Full dump of available sources/events:
lipc-probe -a
lipc-probe com.lab126.appmgrd
lipc-probe com.lab126.winmgr

# Watch chromeState transitions:
lipc-wait-event -s 0 -t 30 com.lab126.winmgr:*
```

Candidates and fallbacks:

| Event | Status | Note |
|---|---|---|
| `appmgrd:appActive` / `appDeactivate` | ASSUMPTION (verify) | carry app id as string param; primary signal |
| `appmgrd:historyChange` | ASSUMPTION | exists on some 5.x builds; not relied on |
| `winmgr` events | ASSUMPTION | only used as diagnostics, not required |

If `appActive`/`appDeactivate` don't exist on 5.12, run
`lipc-probe com.lab126.appmgrd` and change `wait_spec` in `chromed.c` to the
discovered event(s) — the parser matches on any event carrying a quoted
string param, so e.g. `booklet.*`-style sources work with minimal edits.

## Failure modes / exits

- **LipcOpenNoName fails at startup** → framework not up → exits quietly (0).
- **`chromeState` unreadable mid-run** (winmgr gone / KPP dead) → logs and
  exits quietly (0). No restore attempts on a dead framework.
- **`lipc-wait-event` dies repeatedly** (>20 reconnects) → quiet exit.
  A KPP/framework restart should restart chromed (run it from a supervisor
  script or `/etc/upstart`; it is intentionally not self-resurrecting).
- **Restore script fails** → logged (`restore script exit != 0`), state
  machine still advances so it won't hammer the script.
- **SIGTERM/SIGINT** → clean exit, lipc handle closed.
- No EVIOCGRAB, no X grabs, no Xlib linkage at all.

## Restore script expectations

The script (caller-provided) should do what the watchdog does today:
`lipc-set-prop com.lab126.winmgr chromeState 1` and re-raise the KPP
windows / reapply the Java-home XShape clip (e.g. via the repo's
`xshapeclip` / `xraise` tools). chromed runs it synchronously via
`system()`; keep it fast (it blocks the event loop while running).
