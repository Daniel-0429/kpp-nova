# lipcspy result 2026-11-23 (decisive)

## Setup
KPP pid 30630, V1 config, `OPENSSL_armcap=1 LD_PRELOAD=libgtkcompat.so:lipcfake.so:lipcspy.so`.

## Result: NOT a lipc block
```
calls: entered=231 returned=231
UNRETURNED: none - every logged lipc call returned.
slowest returned calls (dt>=100ms): none
calls per thread: tid 30630: 155, 30667: 1, 30669: 37, 30671: 38
```
Slowest observed lipc round-trip 23 ms. So H1a/H1b (lipc/dbus stall) are **falsified**.

## Hang still reproducible
- JS log stops mid-way at `Registering RemoveFromLibraryMiddleware ...`
- kppTopChrome window count = 0
- last Systrace line truncated with no "N ms" → JS thread never returned from a call

## Thread map at freeze
```
ticks tid  wchan
 56  30630 poll_schedule_timeout   <- main/UI, most CPU, poller
 31  30671 futex_wait_queue_me     <- 2nd most CPU; likely JSQueue
  2  30669 futex_wait_queue_me
  0  30673/30672/30670 futex
  0  30668 poll_schedule_timeout
  0  30667 futex
```

## /proc/locks
```
1: POSIX ADVISORY WRITE 30630 00:0e:15303 0 EOF     <- KPP main holds a write lock
```
inode 15303 on device 00:0e is NOT under /var/local (cc.db=32, ksdk.library.settings.db=51),
not found under /tmp or /mnt/us, and 00:0e is not present in /proc/mounts.
→ unresolved: identify this file (possibly deleted-but-open, or a tmpfs/dbus-backed object).

## Implications
- The blocked resource is NOT lipc.
- Remaining candidates: SQLite file lock/short read, GTK/X11 sync call, Hermes std::mutex,
  or a condvar waiting on a callback that never fires.
- cc.db inode 32, no cross-process lock held on it.

---

## Post-lipcspy

2026-11-23, follow-up to the run above. Tags: **V** = verified against local files or kernel
semantics, **I** = inference.

### 1. `00:0e:15303` — major:minor `0:14` is an *anonymous superblock*, and the lock is SQLite's

- **V** `/proc/locks` columns are `id class type access <pid> <maj>:<min>:<inode> <start> <end>`.
  `00:0e` means *major 0, minor 0x0e = 14*; it is not a device called "0e". Major 0 is the
  anonymous-superblock namespace (`get_anon_bdev()`): tmpfs, shmem, devtmpfs, memfd. Those
  superblocks have no `/dev` node, are absent from `/proc/devices` and `/sys/dev/{char,block}`,
  and **`/proc/mounts` has no device-number column at all** — so "00:0e is not in /proc/mounts"
  was a null measurement. The number is only recorded in `/proc/PID/mountinfo` **field 3**.
- **V** the pid field of a POSIX lock is the **tgid** (`task_tgid_vnr`), not the calling tid:
  `30630` does not prove the main thread took it.
- **V** `fcntl()` POSIX locks belong to the **process**, so two threads of one thread group can
  never block on each other's record lock; a blocked waiter appears as an extra `/proc/locks`
  line beginning with `->`. We have one line, no waiter ⇒ **this lock cannot be the freeze**;
  it is a live/leaked lock of a running SQLite connection.
- **V/I** `WRITE` + `0` + `EOF` = `F_SETLK/F_SETLKW`, `l_type=F_WRLCK`, `l_start=0`, `l_len=0`
  — byte-for-byte SQLite's `unixLock()` RESERVED/EXCLUSIVE request. Anonymous superblock + an
  inode `find` cannot reach ⇒ **a deleted SQLite temp DB** (`etilqs_*`, opened with
  `SQLITE_OPEN_DELETEONCLOSE`, unlinked immediately; only the fd keeps it alive). **V**
  `libKindleExternalSQLiteCppShared.so.0` imports `sqlite3_step/prepare_v2/open_v2`, so KSDK
  is a client. If the fd scan prints `/memfd:…` the object is a memfd instead — either way the
  lock is per-process and non-blocking for our threads.
  Consequence: stop hunting this file with `find`; resolve the mount with `mountinfo` and the
  file by `st_dev`+`st_ino` over `/proc/*/fd` (commands in §5, block A).

### 2. Which tid is `JSQueue` — no gdb needed

- **V** `libReactNative.so` imports `pthread_setname_np@GLIBC_2.12` and contains the literals
  `JSQueue` (vaddr `0x2443e8`), `NativeQueue` (`0x242a6b`), `TimerThread` (`0x29f003`)
  ⇒ `/proc/PID/task/TID/comm` is authoritative for role mapping on this build.
- Fallbacks if the names are missing/renamed:
  1. **writer attribution** with the vendor strace already in the bundle (**V** `/app/tools/strace`):
     `-e trace=write` for 1 s; the tid writing `JSConsole` / `[SystraceSection]` is the JS thread.
  2. **lipcspy correlation**: every logged line carries `tid=`; the tid of the JS-issued calls
     (`LipcGetStringProperty(com.lab126.appmgrd, activeView)`, `LipcSetIntProperty(…KPP…)`) is
     the JS thread. Do not rank by call *count* — the Chromebar listener runs on a native thread.
  3. **utime ramp at startup** (no injection): sample utime per tid every 200 ms; the thread
     whose delta tracks the `JSConsole` lines (`loadBundle: 260 ms`, **V**) is JS.
  `/proc/PID/task/TID/children` is useless here (the JS thread forks nothing).

### 3. The decisive experiment: read-only userspace stack scan of the blocked tid (variant of (c))

Rejected (a) and (b): a preload answers one subsystem at a time, needs a new `.so` plus a fresh
run, and the freeze moment moves between runs; `sqlite3_step` *is* interposable (**V**:
`libKindleExternalSQLiteCppShared.so.0` has it undefined ⇒ PLT call), but if the block is in
`pthread_mutex_lock` inside libsqlite3 the log volume is unmanageable. Rejected (d): no JS dump
hook exists (§4). Chosen (c) because it is read-only, works **at freeze**, needs no rebuild/rerun,
and yields the whole chain *and* the role of each tid (the stack contains the JS entry frames).

Feasibility on `3.0.35-lab126` / armv7l:
- **V** `/proc/PID/mem` is readable by root without ptrace attach (the existing
  `tools/diag_library_freeze.sh` already reads the `pollfd[]` from it).
- **V** `/proc/PID/syscall` is readable for live threads (same script); the kernel appends the
  saved `pc` and `sp` of a blocked task (the order of the last two fields differs between kernels —
  the script disambiguates by mapping perms: `pc` lands in an `r-xp` map, `sp` in an anon `rw-p`;
  if the file stops after the args, the script falls back to `/proc/PID/stat` 29/30 `kstkesp/kstkeip`).
- `/proc/PID/task/TID/stack` (if CONFIG_STACKTRACE and the file exists) only gives *kernel* frames
  (`futex_wait_queue_me`) — no userspace chain. That is why the scan is done from `sp` in
  `/proc/PID/mem`: ARM frames push `{…, lr}`, so return addresses survive on the stack even with
  `-fomit-frame-pointer`.
- **Do not SIGSTOP**: the process must keep missing heartbeats, but a stopped process cannot be
  killed cleanly either; reading is atomic enough without it.
- `libstackdump.so.1` (a **V** DT_NEEDED of `KPPMainAppV1`, `sdump_register_signal_handlers`
  imported) is a *crash reporter*: `sdump_log_stack_for()` opens an `AF_INET` socket and
  `send()`s — no local file, no on-demand dump. Not usable here.

Read the result as:

| top frames of the JS tid | verdict |
|---|---|
| `pthread_mutex_lock` ← `sqlite3_step` ← libKindleExternalSQLiteCppShared / libKindleNDKDatabase | **H2 SQLite** in-process mutex |
| `pthread_cond_wait` ← `AbstractLipcEventCache` / libKSDKLibrary | **H3/H4** event that nobody sends |
| `poll/read` ← `dbus_connection_send_with_reply_and_block` / liblipc | **H1** via a lipc entry lipcspy does not wrap (`…WithSender`, hasharray) |
| `poll/write` ← GDK/X11 frames | **H2** GTK/X sync |
| pure Hermes/JSI frames, utime delta > 0 | not blocked — a spin, different bug |
| only libc frames, no app frames | window too small — widen to 64 KB |

### 4. `/app` bundle: no JS-state dump hook

| grep in `KPPMainApp/js/KPPMainApp.js.hbc` | hits | what it is |
|---|---|---|
| `uiQueryHash` | **0** | native-only property (§ below) |
| `freezeTest` | **0** | native-only method (`FreezeDetectionHandler`) |
| `debug_cmds` | **0** | native search-command map |
| `handleSearchTerm` | **0** | native chromebar search pipeline |
| `dump` | 2 | `Failed to dump react tree:` and **`React tree dumps have been temporarily disabled while React is upgraded to Fiber.`** — the RN fibre dump is stubbed out (**V**) |
| `DebugMenu` | 4 | UI overlay (`LaunchDebugMenu`, `showDebugMenuWindow`, `isDebugCmd`, `isDebugMenuEnabled`), needs chrome running + `CHROME_CONFIG` toggle |

- `uiQueryHash` (**V** `KindleIpc::LipcWrapper::registerUiQueryHasharrayPropertyImpl`, and in
  `libReactNative.so` `reactNative::nativeModule::uiManager::accessibility::widgetizationUtils::uiQueryHashCallback`)
  is the KIWI widget-query server (`accessibility::KiwiQueryProcessor`, modes
  `list_and_query_widgets`, `all_widget_properties`; request hash keys `mode`, `QueryId`,
  `requestString`, whose JSON must contain `function`). The callback is
  `AccessibilityManager::collectWidgetInfoRecursively(GtkWidget*, …)` (**V**) ⇒ it returns
  **GTK widget** info (role/label/position/size/text) of rendered RN views, i.e. the *native*
  view tree. It does **not** expose the JS component tree, JS state, pending promises or the JS
  stack — and at the freeze it is empty because chrome window count is 0. How to query it:
  `lipc-probe -v com.lab126.KPPMainApp | grep -iA3 uiquery` confirms registration; the property is
  a hasharray whose `mode` is one of `list_widgets` / `query_widgets` / `list_and_query_widgets`
  and whose `requestString` is JSON that the server parses for a `function` field (**V** string
  `Cannot get 'function' param from request string`) — the reliable client is libkiwi, not a
  hand-built hash:
  `DISPLAY=:0 /app/tools/kiwiNinja -e "console.log(JSON.stringify(kiwi.getAllWidgets()))"`
  (that module is a duk binding to `/usr/lib/libkiwiproxy.so` → `com.lab126.KIWIBridge`, **V**).
  The raw form, if you want it, is
  `printf '{mode = "list_widgets", QueryId = "1", requestString = "…"}' | lipc-hash-prop com.lab126.KPPMainApp uiQueryHash`
  (`lipc-hash-prop` ships with openlipc; skip it if absent on 5.12).
- `freezeTest` (**V** `kpp::mainApp::FreezeDetectionHandler::freezeTestHandle(std::string)`, `stoi`,
  `"Freeze test sleep seconds set to "`, `mainThreadFreezeTestGtkCallback`, `"Freeze detected, kill"`,
  `MethodContainer<FreezeDetectionHandler, std::string>`): a **native string method** that sleeps
  the main thread N seconds so the heartbeat watchdog fires (**I**: it takes the app down through
  the freeze detector, `"Freeze detected, kill"`). It is a detector self-test, not a JS dumper.
- `/app/debug_cmds.json` is `{}` (**V**); the same file exists as
  `/usr/share/webkit-1.0/pillow/debug_cmds.json` and maps *search-box* strings to shell scripts
  (`";311" -> /usr/bin/311.sh`, …). `executeDebugCommand` (**V** string in `KPPMainAppV1`) only
  shells out; `handleSearchTerm` (**V** `KPPChromeDataProvider::handleSearchTerm`) is the chromebar
  search path. Neither touches JS state.
- **Conclusion**: the only way to see where the JS thread *is* at freeze is the stack scan below.

### 5. Device script (copy-paste; run while hung, read-only)

```sh
#!/bin/sh
# stackscan_kpp.sh - post-freeze probe for KPP. Kindle 3.0.35 armv7l, root, read-only.
# No gdb, no ptrace attach, no SIGSTOP (SIGSTOP can trip KPP's own freeze killer).
export LC_ALL=C
PID=${1:-$(pidof KPPMainApp | awk '{print $1}')}
[ -n "$PID" ] || { echo "KPP not running"; exit 1; }
D=/mnt/us/kpp/scan; mkdir -p $D
echo "== pid $PID  cmd: $(tr '\0' ' ' </proc/$PID/cmdline)"

echo "== A1 threads: tid comm state utime stime wchan syscall-nr"
for T in /proc/$PID/task/*; do
  t=${T##*/}; S=$(cat $T/stat 2>/dev/null) || continue
  R=$(echo "$S" | sed 's/^.*) //')
  printf '%s %-16s %s %s %s\n' "$t" "$(cat $T/comm 2>/dev/null)" \
     "$(echo "$R" | awk '{print $1, $12, $13}')" \
     "$(cat $T/wchan 2>/dev/null)" "$(awk '{print $1}' $T/syscall 2>/dev/null)"
done | sort -k4 -nr | head -40

echo "== A2 what is 0:14 (mountinfo field 3 is maj:min; /proc/mounts has NO dev column)"
awk '$3=="0:14"{print "   MOUNTINFO: "$0}' /proc/$PID/mountinfo /proc/self/mountinfo
awk '{print "   "$3" "$5}' /proc/$PID/mountinfo | sort -u | head -25

echo "== A3 lock record, holder fd, inode scan"
grep 15303 /proc/locks
for fd in /proc/$PID/fd/*; do
  set -- $(stat -L -c '%D %i' "$fd" 2>/dev/null)
  [ "$2" = 15303 ] && echo "   FD $fd -> $(readlink $fd)"
done
ls -l /proc/$PID/fd 2>/dev/null | grep -iE "deleted|etilqs" | head
grep -i deleted /proc/$PID/maps 2>/dev/null | head
for m in /tmp /var/tmp /var /dev/shm /dev; do
  find $m -xdev -maxdepth 3 -inum 15303 2>/dev/null
done

echo "== A4 native hooks registered? (read-only)"
lipc-probe -v com.lab126.KPPMainApp 2>/dev/null | grep -iE "freezetest|uiquery|heartbeat" | head

# ---- B: userspace stack scan -------------------------------------------------
inx() { awk -v w="$1" '{split($1,r,"-"); if ($2 ~ /x/ && r[1] <= w && w < r[2]) {f=1;exit}} END{exit !f}' /proc/$PID/maps; }
hex8() { printf '%08x' $((0x${1#0x})) 2>/dev/null; }

scan() { # $1 = tid
  T=$1
  L=$(cat /proc/$PID/task/$T/syscall 2>/dev/null)
  case "$L" in running*) echo "-- tid $T: running (in userspace)"; return;; esac
  if [ -n "$L" ] && [ "$(echo "$L" | wc -w)" -ge 9 ]; then
    A=$(hex8 "$(echo "$L" | awk '{print $(NF-1)}')")
    B=$(hex8 "$(echo "$L" | awk '{print $NF}')")
    PC=$B; SP=$A
    if inx "$A"; then PC=$A; SP=$B; elif inx "$B"; then PC=$B; SP=$A; fi
  else   # syscall gives only nr+args (or is unreadable) -> stat kstkesp(29)/kstkeip(30)
    SP=$(hex8 "$(awk '{print $29}' /proc/$PID/task/$T/stat 2>/dev/null)")
    PC=$(hex8 "$(awk '{print $30}' /proc/$PID/task/$T/stat 2>/dev/null)")
  fi
  SPD=$((0x$SP))
  echo "-- tid $T $(cat /proc/$PID/task/$T/comm) nr=$(echo "${L:-?}" | awk '{print $1}') sp=0x$SP pc=0x$PC"
  [ "$SPD" -gt 0 ] || { echo "   (no sp: syscall='$L'; widen by hand from /proc/$PID/maps)"; return; }
  dd if=/proc/$PID/mem bs=1 skip=$SPD count=12288 2>/dev/null \
    | od -A n -v -t x4 | tr -s ' ' '\n' | grep -v '^$' > $D/words.$T
  cp /proc/$PID/maps $D/maps.$T
  awk 'NR==FNR{n++;s[n]=substr($1,1,8);e[n]=substr($1,10,8);p[n]=$2;m[n]=$6;o[n]=$3;next}
       length($1)==8 { w=tolower($1)
         for(i=1;i<=n;i++) if (p[i] ~ /x/ && s[i] <= w && w < e[i]) {
           printf "   +%-5d 0x%s  %s  start=%s off=%s\n",(FNR-1)*4,w,m[i],s[i],o[i]; break } }' \
      $D/maps.$T $D/words.$T > $D/hits.$T
  head -60 $D/hits.$T
}

JS=$(for T in /proc/$PID/task/*; do
       [ "$(cat $T/comm 2>/dev/null)" = JSQueue ] && echo ${T##*/}; done | head -1)
echo "== B1 JSQueue tid = ${JS:-not found}"
[ -n "$JS" ] && scan "$JS"
echo "== B2 main thread (calibration: expect poll <- g_main_context_iterate)"
scan "$PID"
if [ -z "$JS" ]; then
  echo "== B3 no comm name: scan the 2 busiest futex sleepers"
  for T in $(for T in /proc/$PID/task/*; do
      t=${T##*/}; echo "$t $(awk '{print $14+$15}' $T/stat 2>/dev/null) $(cat $T/wchan 2>/dev/null)"
    done | grep futex | sort -k2 -nr | awk '{print $1}' | head -2); do scan "$T"; done
fi
echo "== done -> $D/ (words.N maps.N hits.N)"
```

Local resolution (copy `scan/` back, then):

```python
# python3 resolve.py  (run in the repo, with scan/ copied back; needs llvm-symbolizer)
# file offset = word - mapstart + mapoff ; vaddr = file offset (+0x8000 only for the EXEC)
import os, struct, subprocess
B = 'redeploy/kpp/app'
def loc(n):
    b = os.path.basename(n)
    for d in ('bin', 'lib'):
        p = os.path.join(B, d, b)
        if os.path.exists(p): return p
    return None
for f in sorted(x for x in os.listdir('scan') if x.startswith('hits.')):
    print('##', f)
    for ln in open('scan/' + f):
        t = ln.split()
        if len(t) < 5: continue
        w, mod = t[1], t[2]
        st, off = t[3].split('=')[1], t[4].split('=')[1]
        p = loc(mod)
        if not p: continue
        fo = int(w, 16) - int(st, 16) + int(off, 16)          # file offset in module
        va = fo + (0x8000 if 'KPPMainAppV1' in mod else 0)     # ELF vaddr
        d = open(p, 'rb').read()
        ins = struct.unpack('<I', d[fo - 4:fo])[0] if fo >= 4 else 0
        bl = ((ins >> 24) == 0xEB) or ((ins & 0xFE000000) == 0xFA000000) or \
             (((ins & 0xFFFF) & 0xF800) == 0xF000 and (((ins >> 16) & 0xD000) == 0xD000))
        s = subprocess.run(['llvm-symbolizer', '--obj=' + p, hex(va)],
                           capture_output=True, text=True).stdout.splitlines()
        print('BL' if bl else '..', mod, hex(va), s[0] if s else '')
```
`BL` = the word is preceded by a call instruction, i.e. a real return address; `..` lines are
mostly stale code-pointer data. On ARM the stack grows down, so the hit at the **lowest** stack
address (`+0`) is the innermost frame (the code that entered libc), and increasing addresses are
its callers.

Decision branches are the table in §3: run this before any further fix attempts; each branch
invalidates a different set of the §5 fixes in `FINDINGS_2026-11-23.md`.
