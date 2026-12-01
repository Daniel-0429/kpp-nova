#!/bin/sh
# Name: Start ReactUI — KPP Nova engine launcher (the ONE script to tap)
#
# KPP Nova: starts everything the 5.16 UI needs on a 5.12.2.2 Kindle:
#   1. 5.16 /app tree + appmgrd + libappmgr (bind mounts, reboot restores)
#   2. V2 (home/library), Juno status bar
#   3. UIWatch (auto-injects the 5.16 reader toolbar when a book opens)
#   4. Juno health monitor (auto-restarts Juno+V2 if the status bar hangs)
#
# Also an UPDATE TOOL: if the firmware trees on the device are missing or older
# than what this device currently runs, it can (re)generate them from this
# device's own /app — see `extract` below.
#
# Requirements (one-time, per device):
#   - firmware 5.16.2.1.1 installed at least once (leaves the 5.16 files in
#     the update package cache), OR the files copied from another 5.16 device
#   - the 5.16 /app tree present at /mnt/us/kpp/app16  (kpp_extract.sh)
#   - 5.16 appmgrd + libappmgr at /mnt/us/kpp/appmgr516/  (kpp_extract.sh)
#
# Usage:
#   tap this script in the library        = start everything
#   sh Start_ReactUI.sh extract           = (re)generate app16/appmgr516 from
#                                           this device's own /app + /usr
#   sh Start_ReactUI.sh stop              = stop V2/Juno/watcher (unmounts too)
#   sh Start_ReactUI.sh status            = show what is running

# ---- detach so a tap-to-run launch survives the UI changes ----
if [ "${KPP_START_DETACHED:-0}" != "1" ]; then
    export KPP_START_DETACHED=1
    exec setsid sh "$0" "$@" < /dev/null > /dev/null 2>&1
fi

K=/mnt/us/kpp
LOG=$K/start_reactui.log
exec >> "$LOG" 2>&1
echo "=== Start ReactUI $(date) args=$1 ==="

# ---------------------------------------------------------------- extract --
# One-time generation of the 5.16 trees from this device's own firmware.
# Safe to re-run any time; overwrites the local trees.
if [ "$1" = "extract" ]; then
    echo "== extracting 5.16 runtime from this device =="
    mkdir -p "$K/app16" "$K/appmgr516"
    cp -r /app/. "$K/app16/"                       # KPP UI + libs + resources
    cp -p /usr/bin/appmgrd "$K/appmgr516/appmgrd"  # 5.16 window manager
    cp -p /usr/lib/libappmgr.so.1.0 "$K/appmgr516/libappmgr.so.1.0"
    echo "== done =="
    du -sh "$K/app16" "$K/appmgr516"
    exit 0
fi

# ------------------------------------------------------------------- stop --
if [ "$1" = "stop" ]; then
    kill -9 $(pidof KPPMainAppV2) 2>/dev/null
    kill -9 $(pidof JunoStatusBarDriver) 2>/dev/null
    kill -9 $(cat "$K/uiwatch.pid" 2>/dev/null) 2>/dev/null
    kill -9 $(pidof xhotspots) 2>/dev/null
    rm -f "$K/uiwatch.pid" "$K/xhotspots.pid"
    for m in $(grep "$K/app16 /app\|appmgr516" /proc/self/mountinfo | awk '{print $5}' | sort -ur); do
        umount "$m" 2>/dev/null
    done
    echo "stopped; mounts left: $(grep -c "$K/app16\|appmgr516" /proc/self/mountinfo)"
    exit 0
fi

# ----------------------------------------------------------------- status --
if [ "$1" = "status" ]; then
    echo "v2=$(pidof KPPMainAppV2) juno=$(pidof JunoStatusBarDriver)"
    echo "watch=$(cat "$K/uiwatch.pid" 2>/dev/null) hotspots=$(pidof xhotspots)"
    echo "mounts=$(grep -c "$K/app16\|appmgr516" /proc/self/mountinfo)"
    echo "activeApp=$(LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)"
    exit 0
fi

# ============================================================== START FLOW ==

# wait for display + framework (tap-to-run may start very early)
i=0
while [ $i -lt 30 ]; do
    DISPLAY=:0 xwininfo -root >/dev/null 2>&1 && [ -n "$(pidof cvm)" ] && break
    sleep 2; i=$((i+1))
done
echo "wait: x=$(DISPLAY=:0 xwininfo -root >/dev/null 2>&1 && echo up || echo down) cvm=$(pidof cvm)"

# self-extract if the trees are missing (first run on a 5.16 device)
if [ ! -d "$K/app16/bin" ] || [ ! -f "$K/appmgr516/appmgrd" ]; then
    echo "trees missing -> extracting from this device (must be 5.16 firmware!)"
    fw=$(cat /etc/prettyversion.txt 2>/dev/null | grep -oE "5\.[0-9.]+" | head -1)
    case "$fw" in
        5.16*) sh "$0" extract ;;
        *) echo "ERROR: this device is NOT on 5.16 ($fw) and no trees exist."
           echo "Install 5.16.2.1.1 first, run this script once on it, then copy"
           echo "/mnt/us/kpp/app16 + appmgr516 back to the 5.12 device."
           exit 1 ;;
    esac
fi

[ -d "$K/app16/bin" ] || { echo "ERROR: app16 tree missing"; exit 1; }
[ -f "$K/appmgr516/appmgrd" ] || { echo "ERROR: appmgr516 missing"; exit 1; }

# ---- 1. stop previous instances ----
kill -9 $(pidof KPPMainAppV2) 2>/dev/null
kill -9 $(pidof JunoStatusBarDriver) 2>/dev/null
kill -9 $(cat "$K/uiwatch.pid" 2>/dev/null) 2>/dev/null
kill -9 $(pidof xhotspots) 2>/dev/null
rm -f "$K/uiwatch.pid" "$K/xhotspots.pid"
sleep 2

# ---- 2. /app -> app16 (5.16 tree) ----
if ! grep -q "/kpp/app16 /app\|$K/app16 /app" /proc/self/mountinfo; then
    for i in 1 2 3; do umount /app 2>/dev/null && sleep 1 || break; done
    mount --bind "$K/app16" /app 2>/dev/null
fi
[ -f /app/bin/KPPMainAppV2 ] || { echo "ERROR: /app mount failed"; exit 1; }
printf "isKPPChromeEnabled=true\nchromeReleaseVersion=2\n" > /var/local/CHROME_CONFIG

# ---- 3. 5.16 appmgrd + libappmgr ----
if ! grep -q "$K/appmgr516/appmgrd /usr/bin/appmgrd" /proc/self/mountinfo; then
    mount --bind "$K/appmgr516/appmgrd" /usr/bin/appmgrd 2>/dev/null
fi
if ! grep -q "$K/appmgr516/libappmgr.so.1.0 /usr/lib/libappmgr.so.1.0" /proc/self/mountinfo; then
    mount --bind "$K/appmgr516/libappmgr.so.1.0" /usr/lib/libappmgr.so.1.0 2>/dev/null
fi
if ! lipc-get-prop com.lab126.appmgrd activeContext >/dev/null 2>&1; then
    stop appmgrd 2>/dev/null; sleep 4; start appmgrd 2>/dev/null; sleep 6
fi
echo "appmgrd=$(pidof appmgrd) activeContext=$(lipc-get-prop com.lab126.appmgrd activeContext 2>&1)"

# ---- 4. Juno FIRST (V2 queries it for the status-bar inset at startup; a
#         hung Juno = wrong geometry. Fresh instance every start.) ----
kill -9 $(pidof JunoStatusBarDriver) 2>/dev/null; sleep 2
cd /app
DISPLAY=:0 LD_LIBRARY_PATH=/app/lib:/usr/lib OPENSSL_armcap=1 \
LD_PRELOAD="$K/lipcfake.so" \
setsid /app/bin/JunoStatusBarDriver >> "$K/junostatus.log" 2>&1 < /dev/null &
sleep 6
echo "juno=$(pidof JunoStatusBarDriver)"

# ---- 5. start V2 ----
LD_LIBRARY_PATH=/app/lib:/usr/lib \
OPENSSL_armcap=1 \
LD_PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so" \
DISPLAY=:0 \
setsid /app/bin/KPPMainAppV2 > "$K/run16.log" 2>&1 < /dev/null &
sleep 20
echo "v2=$(pidof KPPMainAppV2)"

# first screen notification (5.16 winmgr event; 5.12 never sends it)
"$K/sendevt" com.lab126.KPPMainApp first_screen_notify >/dev/null 2>&1
sleep 8

# ---- 6. adoption ----
sqlite3 /var/local/appreg.db \
  "update associations set defaultAssoc='false' where interface='application' and contentId='none' and handlerId='com.lab126.booklet.home';
   update associations set defaultAssoc='true'  where interface='application' and contentId='none' and handlerId='com.lab126.KPPMainApp';"
sqlite3 /var/local/appreg.db \
  "insert or replace into properties(handlerId,name,value) values('com.lab126.KPPMainApp','defaultContext','context=0');" 2>/dev/null
lipc-set-prop com.lab126.appmgrd startdefault 1 >/dev/null 2>&1

V2WIN=""
i=0
while [ $i -lt 30 ]; do
    sleep 2
    V2WIN=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
            grep 'L:A_N:application' | grep 'ID:com.lab126.KPPMainApp' |
            awk '{print $1}' | head -1)
    [ -n "$V2WIN" ] && break
    [ $((i % 5)) -eq 4 ] && lipc-set-prop com.lab126.appmgrd startdefault 1 >/dev/null 2>&1
    i=$((i+1))
done
echo "content win=$V2WIN (waited $((i*2))s)"

# ---- 7. hide legacy Java bars ONLY if V2 owns the screen (fail-safe) ----
if [ -n "$V2WIN" ]; then
    for w in $(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
               grep -E 'titleBar_ID:system|searchBar_ID:system' | awk '{print $1}'); do
        DISPLAY=:0 "$K/xunmap" "$w" >/dev/null 2>&1
    done
else
    echo "WARN: no V2 content window -- leaving Java UI untouched (fail-safe)"
    echo "RESULT: FAILED"
    exit 1
fi

# ---- 8. watcher (reader chrome injection) ----
[ -f "$K/V2_UIWatch.sh" ] && ( setsid sh "$K/V2_UIWatch.sh" >/dev/null 2>&1 & )

# ---- 9. Juno health monitor: a hung Juno returns lipc timeouts and V2 then
#         computes a full-screen layout (lost geometry). Watch and auto-heal. ----
( setsid sh -s >> "$K/juno_monitor.log" 2>&1 <<'WATCH'
K=/mnt/us/kpp
while true; do
    sleep 60
    [ -n "$(pidof KPPMainAppV2)" ] || continue
    # only health-check while KPP home is foreground: other apps (store,
    # reader) block/slow Juno's lipc legitimately and a restart there would
    # kill the app the user is in
    app=$(LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)
    [ "$app" = "com.lab126.KPPMainApp" ] || continue
    # a healthy Juno answers the lipc query quickly; a hung one times out
    ok=$(timeout 5 lipc-get-prop com.lab126.gtkstatusbar brightnessView >/dev/null 2>&1 && echo yes || echo no)
    if [ "$ok" != "yes" ]; then
        echo "$(date) juno hung -> restarting juno + v2" >> "$K/juno_monitor.log"
        kill -9 $(pidof JunoStatusBarDriver) 2>/dev/null
        kill -9 $(pidof KPPMainAppV2) 2>/dev/null
        sleep 3
        cd /app
        DISPLAY=:0 LD_LIBRARY_PATH=/app/lib:/usr/lib OPENSSL_armcap=1 \
        LD_PRELOAD="$K/lipcfake.so" \
        setsid /app/bin/JunoStatusBarDriver >> "$K/junostatus.log" 2>&1 < /dev/null &
        sleep 6
        LD_LIBRARY_PATH=/app/lib:/usr/lib OPENSSL_armcap=1 \
        LD_PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so" \
        DISPLAY=:0 \
        setsid /app/bin/KPPMainAppV2 >> "$K/run16.log" 2>&1 < /dev/null &
        sleep 20
        lipc-set-prop com.lab126.appmgrd startdefault 1 >/dev/null 2>&1
        echo "$(date) juno+v2 restarted" >> "$K/juno_monitor.log"
    fi
done
WATCH
) &

echo "kppV2=$(pidof KPPMainAppV2) juno=$(pidof JunoStatusBarDriver)"
echo "RESULT: DONE"
