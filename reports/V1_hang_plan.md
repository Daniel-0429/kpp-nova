# V1 hang after factory restore — prioritized diagnosis & repair plan

Context: V1 (chromeReleaseVersion=1) starts, JS init reaches middleware registration
("Registering RemoveSamplePrompt middleware ... 'com.amazon.librar[cut]") then hangs.
Never logs `Sending appStarted appID=LEGACY_HOME`, never creates kppTopChrome/kppBottomChrome.
Bare run (no lipcfake) also hangs → lipcfake is NOT the cause. Factory restore rebuilt
appreg.db and /var/local; device is UNREGISTERED.

Legend: 🖐 = user's hands on device (UI), 💻 = SSH.

## Step 1 — Re-register the device (cheapest, most likely fix) 🖐

Why: KPP chrome init queries registration/household services during startup. On a
factory-restored (deregistered) device these return empty/error; pre-incident V1 runs
were on a REGISTERED device. This is the biggest behavioral delta besides appreg.

1. 🖐 On the device: Settings → Register (or complete OOBE sign-in) with the Amazon
   account. Needs Wi-Fi. Skip "special offers" choices as before.
2. 💻 Verify registration took:

```sh
lipc-get-prop com.lab126.amazonRegistrationService isRegistered   # expect 1
lipc-get-prop com.lab126.amazonRegistrationService accountType    # e.g. AMAZON / DEVICE
lipc-get-prop com.lab126.quickactions getSyncState 2>&1           # sanity
```

Decision: isRegistered=1 → run `ReactUI_On`, then go to Step 3 to confirm via log diff.
If it still hangs at the same line → Step 2. (Note: pre-incident there was a
`isRegistered=1` residue even while deregistered — if the property now reads 1 but the
account is genuinely unregistered, registration state is stale, which itself is a
suspect; registering fixes the whole chain regardless.)

## Step 2 — Restart the GUI framework (reload appreg/lipc registrations) 💻

Why: appreg.db was hand-edited with sqlite3 while kaf/appmgrd may have cached the old
(missing) state; framework restart forces a clean re-read of appreg.db + lipc
registrations. dropbear is a standalone upstart job and survives framework restart
(SSH stays up), but the whole GUI blanks for ~1 min — don't panic.

```sh
lipc-set-prop com.lab126.kaf restartFramework
sleep 90; lipc-get-prop com.lab126.appmgrd activeApp   # wait for framework back
```

Then 💻 `ReactUI_On`. If still hangs at the same middleware line → Step 3.
Risk note: if the framework fails to come back (white screen again), fall back to a
40-second hard power restart — do NOT factory restore again.

## Step 3 — Log diff (the decisive evidence) 💻

run.log has pre-incident good-run pids (multi-pid file) and the hanging pid. Find them:

```sh
grep -n "Sending appStarted" /mnt/us/kpp/run.log        # good-run lines → note their pid & pid's first line no.
grep -n "Registering RemoveSamplePrompt middleware" /mnt/us/kpp/run.log
```

Extract one good pid's full sequence and the hanging pid's, then diff:

```sh
GOOD=<good_pid>; BAD=<bad_pid>
awk -v p="$GOOD" '$0 ~ "\\["p"\\]" || $0 ~ p' /mnt/us/kpp/run.log > /tmp/good.txt   # adapt pattern to actual log format
awk -v p="$BAD"  '$0 ~ "\\["p"\\]" || $0 ~ p' /mnt/us/kpp/run.log > /tmp/bad.txt
diff /tmp/good.txt /tmp/bad.txt | head -40
```

If pids aren't embedded per-line, instead use line ranges: the good run's block spans
from its first init line to "Sending appStarted"; take lines 1–80 of each block and diff.

**The first line present in good but absent in hang = exact hang point.** In particular,
identify which lipc service/property the good run queries right AFTER the middleware
registration block — that pending call is what it's stuck waiting on:

```sh
grep -A6 "RemoveSamplePrompt middleware" /tmp/good.txt | grep -i "lipc\|GetProp\|service" | head
```

Common candidates to check directly (read-only, safe):

```sh
lipc-get-prop com.lab126.appmgrd activeApp
lipc-get-prop com.lab126.windowmanager 2>&1
sqlite3 /var/local/appreg.db "select * from handler where handlerId like '%KPP%'"   # V1: chromeReleaseVersion=1 row present?
sqlite3 /var/local/appreg.db "select * from properties where lipcId like '%KPP%'"
```

Decision: if the next good-run line is a registration/household query → Step 1 was the
right fix but registration state is still wrong (re-check `isRegistered`, reboot device
once 🖐). If it's a window/appmgr query → appreg completeness (Step 5). If it's a
/var/local file open → Step 6.

## Step 4 — Verbose logging at the hang point 💻

Escalate log levels before the next attempt (KPP reads logLevel via lipc):

```sh
lipc-set-prop com.lab126.kppMainApp logLevel debug 2>&1
lipc-set-prop com.lab126.chromebar  logLevel debug 2>&1
lipc-set-prop com.lab126.appmgrd    logLevel debug 2>&1
tail -f /mnt/us/kpp/run.log         # in one SSH session while ReactUI_On runs in another
# system-side log (framework messages KPP waits on):
grep -i "KPPMainApp\|appStarted\|register" /var/log/messages | tail -40
```

Also check debug_cmds.json (shipped with /app) for extra verbosity switches:
`cat /app/info/debug_cmds.json | grep -i log`. If a property is rejected
("no such prop"), ignore — not all services expose logLevel on 5.12.2.2.

## Step 5 — appreg.db completeness check 💻

⚠️ No appreg.db backup exists anywhere: repo `redeploy/kpp/` contains only app+scripts;
the `kpp_backup/appreg.db.bak` that lived on the old user partition was wiped. So we
check internal consistency instead of diffing:

```sh
sqlite3 /var/local/appreg.db ".tables"
sqlite3 /var/local/appreg.db "select handlerId,associationId from handler"
sqlite3 /var/local/appreg.db "select lipcId,name,value from properties where lipcId like '%KPP%'"
ls /app/info/ && cat /app/info/version_KPPMainApp.txt
```

Required for V1 (compare against a reference KPP — e.g. re-read redeploy notes/STATE.md):
- handler row: handlerId `com.lab126.KPPMainApp`, association present
- properties: `chromeReleaseVersion=1`, `keepLoaded`, `lipcId` set
- Cross-check the DB actually on-disk is what KPP sees (framework may cache): after
  any sqlite edit, redo Step 2 (restartFramework).

Decision: if `chromeReleaseVersion` is missing or =2 → fix with sqlite3, restartFramework.
If appreg looks complete → move to Step 6.

## Step 6 — /var/local state vs healthy-system reference 💻

Factory restore rebuilt /var/local; no pre-incident backup exists. Use the PW3 5.13.7
extract as a checklist of WHICH paths a healthy system has (not contents — firmware
differs):

```sh
ls /home/Daniel/workspace/opencode/ReactUI_on_K7/extract/pw3_5.13.7/rootfs_full/var/local/   # on the PC
# On the device, verify existence of the KPP-relevant ones:
ls -la /var/local/system/ 2>&1        # registration/ files
ls -la /var/local/wan/ 2>&1
ls -la /var/local/appreg.db
```

Known important: /var/local/system/registration* and device persistent IDs. If
registration-related files are empty/missing while Step 1 was done, a full device
reboot 🖐 (not framework restart) lets regd rewrite them from the registration service.

## Step 7 — After V1 is restored (cleanup, non-blocking) 💻

- V2 leftovers are inert for V1: `rnshim3.so` in /app/lib only activates via
  LD_PRELOAD, which ReactUI_On (V1) doesn't set. No action needed, optionally
  `mv /app/lib/rnshim3.so /app/lib/rnshim3.so.disabled` for hygiene.
- `KPPMainAppV1_r4` patched binary on device is fine: ReactUI_On launches the
  ORIGINAL /app/bin/KPPMainApp — verify: `head -c200 /app/bin/KPPMainApp | strings | grep -i r4` (expect nothing; keep original untouched).
- Re-enable the usual pre-V2 discipline checks before any future V2 experiment
  (DISABLE_CORE_DUMP, watchdog single-instance).

## Order summary

1. 🖐 Register → ReactUI_On (most likely fix, zero risk)
2. 💻 restartFramework → ReactUI_On (appreg reload)
3. 💻 run.log diff → pinpoint hang line (do this regardless; it's the evidence)
4. 💻 verbose lipc logging + retry
5. 💻 appreg.db internal consistency check
6. 💻 /var/local checklist + full device reboot 🖐
