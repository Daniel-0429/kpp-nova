# k7touchd — KPP bottom-bar touch for Kindle 7

`k7touchd` makes the KPP bottom bar (screen `y >= 710`, 600×90) tappable while
the old Java UI keeps owning the rest of the screen.

Target: Kindle 7 (2014, i.MX6SL, Linux 3.0.35), `zforce2` on
`/dev/input/event1`. No libevdev; raw `read()` + ioctls only.

## 1. What the device actually reports

```
B: EV=b              -> EV_SYN | EV_KEY | EV_ABS
B: KEY=6420 0 ...    -> BTN_TOOL_FINGER, BTN_TOUCH,
                        BTN_TOOL_DOUBLETAP, BTN_TOOL_TRIPLETAP
B: ABS=2608000 0     -> ABS_MT_SLOT, ABS_MT_POSITION_X,
                        ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID
```

ABS decode: word 1 (`0x02608000`) covers codes 32..63; bits 25, 22, 21, 15
are codes 57, 54, 53, 47:

| code | macro | meaning |
|---|---|---|
| 47 (0x2f) | `ABS_MT_SLOT` | protocol-B slot selector |
| 53 (0x35) | `ABS_MT_POSITION_X` | finger X |
| 54 (0x36) | `ABS_MT_POSITION_Y` | finger Y |
| 57 (0x39) | `ABS_MT_TRACKING_ID` | >=0 starts a contact, -1 ends it |

There is **no `ABS_X`/`ABS_Y`, no pressure axis and no `ABS_MT_TOUCH_MAJOR`**.
This is a pure type-B multitouch device: position must be read from the MT
axes, and contact lifetime comes from `ABS_MT_TRACKING_ID`, not `BTN_TOUCH`.

KEY decode is an inference, marked as such. The low half-word `0x6420` has
bits 5/10/13/14 set, which maps exactly onto the button block starting at
`0x140`: **325 `BTN_TOOL_FINGER`, 330 `BTN_TOUCH`, 333 `BTN_TOOL_DOUBLETAP`,
334 `BTN_TOOL_TRIPLETAP`**. Any other placement of the same hex in the key
bitmap yields codes that are not defined for this kind of device, so this is
the only sensible reading. `--dump` prints symbolic names and settles it on
the device.

**Unverified assumptions** (check with `--dump` / `ev.log`): the ABS axis
maximum (could be 799 or 4095 — the daemon reads it and logs the computed
threshold), whether `/dev/uinput` exists on this kernel, and whether the old
UI honours X input shapes for duplicate suppression.

## 2. Build and deploy

```sh
cd tools
make                      # zig cc -target arm-linux-musleabi -static -s
make selftest             # host-only unit tests (no root, no device)
file k7touchd             # ELF 32-bit ARM, statically linked
```

Manual build (identical to the Makefile):

```sh
zig cc -target arm-linux-musleabi -static -O2 -Wall -Wextra -s \
       -o k7touchd k7touchd.c
```

```sh
mkdir -p /mnt/us/kpp
scp k7touchd root@<kindle>:/mnt/us/kpp/
```

## 3. Use

### Step 1 — validate the protocol, change nothing

```sh
/mnt/us/kpp/k7touchd --dump | tee /mnt/us/kpp/ev.log
```

Touch the content area, the search bar and the bottom bar. Confirm in the log:

* `[classify] slot=… y=… thr=… -> pass|BOTTOM` appears on every new contact;
* the startup block shows `protocol: MT-B`, the `abs` min/max and
  `bottom bar: screen y>=710 of 800 -> abs y>=…`;
* bottom-bar contacts say `BOTTOM`, content contacts say `pass`.

Pass `--bottom-y-raw N` if the computed threshold is wrong (for example a
device that reports inverted or scaled Y).

Troubleshooting at this stage:

* `--dump` prints nothing while touching: the node is wrong (`--dev`), or
  another process holds `EVIOCGRAB` on it — readers then simply get no events.
  Check `cat /proc/bus/input/devices`.
* Coordinates swapped or inverted: stop and report the raw `ev.log`; the
  classification assumes portrait `x`/`y` as reported by `zforce2`.
* No virtual device in the log: `/dev/uinput` is missing or the module is not
  loaded. Grab mode falls back to listener mode automatically.

### Step 2 — listener mode (recommended)

```sh
/mnt/us/kpp/k7touchd --daemon \
  --bottom-cmd 'if [ %x -lt 300 ]; then lipc-set-prop com.lab126.appmgrd start app://com.lab126.KPPMainApp; else lipc-set-prop com.lab126.appmgrd start app://com.lab126.store; fi'
```

`%x`, `%y` and `%slot` are replaced with the tap coordinates before `/bin/sh
-c` runs. The command is executed in a detached child, so a hanging `lipc`
call cannot stall the input loop. All output of the command is appended to the
log.

Listener mode never opens the device exclusively: the old UI receives the same
events. To stop the old UI from also acting on the bottom bar, clip the old
home window's input shape above `y=710`:

```sh
/mnt/us/kpp/xshapeclip <window-id> 600 710
```

(That tool sets both bounding and input shape. Whether the 5.12 window manager
honours the input shape still has to be verified; if it does not, the bottom
90 px of the old home screen may react as well — check what is actually there
before adding more machinery.)

### Step 3 — grab + pass-through (experimental)

```sh
/mnt/us/kpp/k7touchd --grab --bottom-cmd '…'
```

This takes `EVIOCGRAB` on `event1`, creates `k7touchd-virtual` via uinput with
all capabilities and abs ranges copied, and re-emits every frame except
contacts born in the bottom bar. Bottom contacts are swallowed and trigger the
command instead.

Before it runs, it waits for 250 ms of input silence (max 2 s) and refuses to
grab if a touch is in progress; grabbing mid-contact could leave the old UI
with a phantom pressed finger.

**Expect this mode not to work with the stock UI without extra setup.** The
Kindle window manager / Java input path opens a fixed device node (normally
`/dev/input/event1`) and will not automatically adopt a new uinput device.
Mode B is useful only after teaching the input stack about the virtual device
(or for a clean-room UI). If `/dev/uinput` is missing, the daemon logs it and
falls back to listener mode automatically.

## 4. Risks and recovery

* **Listener mode cannot break touch.** It only reads. `killall k7touchd`
  (or `kill -9`) is always safe.
* **Grab mode is fd-scoped.** The kernel releases `EVIOCGRAB` when the last
  descriptor is closed, so process exit — including SIGKILL, panic or OOM —
  restores the real touchscreen. The uinput device disappears with its fd.
  Graceful exit additionally emits releases for all announced contacts.
* If uinput setup fails, the daemon releases the grab before continuing. If a
  uinput write fails later, it destroys the virtual device and releases the
  grab, so touch is never left silent.
* `SYN_DROPPED` (our reader fell behind) resets local state and releases every
  contact on the virtual device. A contact that is still physically down is
  then ignored until it is lifted; this is deliberate — a stuck contact is
  worse than a missed drag.
* Do not add either mode to `/etc/upstart` before the SSH recovery channel has
  been reboot-tested and the log looks correct.
* If the kernel unregisters the input device (some suspend paths do), `read()`
  returns `ENODEV` and the daemon exits cleanly. For an always-on setup, run it
  in the foreground under a respawn loop rather than with `--daemon`:
  `while :; do /mnt/us/kpp/k7touchd --bottom-cmd '…'; sleep 1; done`
* If touch ever seems dead: `killall k7touchd`, then check
  `cat /proc/bus/input/devices` and `/mnt/us/kpp/touch.log`. Removing power is
  the last resort; there is no persistent state to undo.

## 5. Files

| file | purpose |
|---|---|
| `k7touchd.c` | the daemon (listener and grab modes) |
| `k7touchd_selftest.c` | host-side frame/state-machine tests |
| `Makefile` | cross build + `make selftest` |
