#!/bin/sh
# Name: ReactUI V2_16 (5.16 KPPMainAppV2 + Juno) — working recipe (2026-11-27)
# Author: Daniel
#
# Runs the 5.16 KPPMainAppV2 (full V2: home cards, Library grid, settings with
# native toolbar) on the 5.12.2.2 Kindle.
#
# ROOT CAUSE (STATE.md 2.44): V2 only creates its content window once appmgrd
# owns it as the foreground app.  5.12's appmgrd has no activeContext /
# startView / history protocol, so V2 stays in "Initialising..." forever.
# FIX: bind-mount 5.16's appmgrd + libappmgr (non-persistent, reboot restores),
# restart appmgrd, start V2, then `startdefault` makes 5.16 appmgrd adopt the
# running V2 (matched by lipcId) -> activeApp=com.lab126.KPPMainApp ->
# content window L:A_N:application_AKB:true_ID:com.lab126.KPPMainApp.
#
# Requires (one-time):
#   /mnt/us/kpp/app16               flattened 5.16 /app tree
#   /mnt/us/kpp/appmgr516/appmgrd   5.16 appmgrd
#   /mnt/us/kpp/appmgr516/libappmgr.so.1.0
#   cc.db p_subType column          (backup: /mnt/us/kpp/cc.db.bak)

# ---- 0. detach from whatever launched us (KUAL / tap-to-run / ssh) ----
# The UI changes below can kill the launcher's process group; re-exec in a new
# session so a tap-to-run launch survives it.
if [ "${KPP_V2_DETACHED:-0}" != "1" ]; then
    export KPP_V2_DETACHED=1
    exec setsid sh "$0" "$@" < /dev/null > /dev/null 2>&1
fi

K=/mnt/us/kpp
LOG=$K/reactui_v2_16.log
: > "$LOG" 2>/dev/null
exec >> "$LOG" 2>&1
echo "== ReactUI V2_16 $(date) =="

# wait for display + framework (tap-to-run may start very early)
i=0
while [ $i -lt 30 ]; do
    DISPLAY=:0 xwininfo -root >/dev/null 2>&1 && [ -n "$(pidof cvm)" ] && break
    sleep 2; i=$((i+1))
done
echo "wait: x=$(DISPLAY=:0 xwininfo -root >/dev/null 2>&1 && echo up || echo down) cvm=$(pidof cvm)"

[ -d "$K/app16/bin" ] || { echo "ERROR: app16 tree missing"; exit 1; }
[ -f "$K/appmgr516/appmgrd" ] || { echo "ERROR: appmgr516 missing"; exit 1; }

# ---- 1. kill our V2/Juno (leave the framework alone) ----
kill -9 $(pidof KPPMainAppV2) 2>/dev/null
for p in $(ps -ef | grep "[V]2_KbHelper" | awk "{print \$2}"); do kill -9 "$p" 2>/dev/null; done
sleep 2

# ---- 2. /app -> app16 (5.16 tree) ----
if ! grep -q "/kpp/app16 /app\|$K/app16 /app" /proc/self/mountinfo; then
    for i in 1 2 3; do umount /app 2>/dev/null && sleep 1 || break; done
    mount --bind "$K/app16" /app 2>/dev/null
fi
[ -f /app/bin/KPPMainAppV2 ] || { echo "ERROR: /app mount failed"; exit 1; }
printf "isKPPChromeEnabled=true\nchromeReleaseVersion=2\n" > /var/local/CHROME_CONFIG

# ---- 3. 5.16 appmgrd + libappmgr (bind mount, non-persistent) ----
if ! grep -q "$K/appmgr516/appmgrd /usr/bin/appmgrd" /proc/self/mountinfo; then
    mount --bind "$K/appmgr516/appmgrd" /usr/bin/appmgrd 2>/dev/null
fi
if ! grep -q "$K/appmgr516/libappmgr.so.1.0 /usr/lib/libappmgr.so.1.0" /proc/self/mountinfo; then
    mount --bind "$K/appmgr516/libappmgr.so.1.0" /usr/lib/libappmgr.so.1.0 2>/dev/null
fi
# restart appmgrd so it loads 5.16 libappmgr (gives activeContext/startView)
if ! lipc-get-prop com.lab126.appmgrd activeContext >/dev/null 2>&1; then
    stop appmgrd 2>/dev/null; sleep 4; start appmgrd 2>/dev/null; sleep 6
fi
echo "appmgrd=$(pidof appmgrd) activeContext=$(lipc-get-prop com.lab126.appmgrd activeContext 2>&1)"

# ---- 4. start V2 ----
cd /app || exit 1
LD_LIBRARY_PATH=/app/lib:/usr/lib \
OPENSSL_armcap=1 \
LD_PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so" \
DISPLAY=:0 \
setsid /app/bin/KPPMainAppV2 > "$K/run16.log" 2>&1 < /dev/null &

# Juno status bar starts in parallel (does not depend on V2's content window).
# Reuse a running instance (single-instance guard) so repeat runs do not flicker.
if ! pidof JunoStatusBarDriver >/dev/null 2>&1; then
    cd /app
    DISPLAY=:0 LD_LIBRARY_PATH=/app/lib:/usr/lib OPENSSL_armcap=1 \
    LD_PRELOAD="$K/lipcfake.so" \
    setsid /app/bin/JunoStatusBarDriver >> "$K/junostatus.log" 2>&1 < /dev/null &
fi

sleep 20
echo "v2=$(pidof KPPMainAppV2)"

# first screen notification (5.16 winmgr event; 5.12 never sends it)
"$K/sendevt" com.lab126.KPPMainApp first_screen_notify >/dev/null 2>&1
sleep 8

# ---- 5. make appmgrd adopt V2 as the foreground app ----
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
    # adoption can be lost if V2 was still initialising when startdefault ran;
    # re-issue every ~10s until the content window shows up
    [ $((i % 5)) -eq 4 ] && lipc-set-prop com.lab126.appmgrd startdefault 1 >/dev/null 2>&1
    i=$((i+1))
done
echo "content win=$V2WIN (waited $((i*2))s) activeApp=$(lipc-get-prop com.lab126.appmgrd activeApp 2>&1)"

# ---- 6. hide the legacy Java title/search bars ONLY if V2 owns the screen ----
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

# ---- 8. keyboard helper ----
[ -f "$K/V2_KbHelper.sh" ] && ( sh "$K/V2_KbHelper.sh" >/dev/null 2>&1 & )

# ---- 9. auto reader-mode watcher (injects 5.16 reader chrome on book open) ----
[ -f "$K/V2_UIWatch.sh" ] && ( setsid sh "$K/V2_UIWatch.sh" >/dev/null 2>&1 & )

echo "kppV2=$(pidof KPPMainAppV2) juno=$(pidof JunoStatusBarDriver)"
echo "RESULT: DONE"
