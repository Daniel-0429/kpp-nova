#!/bin/sh
# Name: ReactUI V2 (Control Center demo)
# Author: Daniel
#
# Runs the ported KPP in V2 mode (GetCards bytecode patch), with the 5.13.7
# Juno status bar and the factory control center (tap the status-bar pill).
# The home body is fed via a HomeLoad device event (rnshim8) - currently one
# demo card.  Switch back with ReactUI_On.sh (V1), which also restores the
# original hbc.

# Ensure /app is the kpp/app bind mount (lost on reboot).
if ! grep -q "fsp /app" /proc/mounts 2>/dev/null || [ ! -f /app/bin/KPPMainApp ]; then
    mount -o bind /mnt/us/kpp/app /app 2>/dev/null
fi
#
# Log: /mnt/us/kpp/reactui_v2.log

K=/mnt/us/kpp
HBC_DIR=/mnt/us/kpp/app/KPPMainApp/js
LOG=$K/reactui_v2.log
: > "$LOG" 2>/dev/null
exec >> "$LOG" 2>&1
echo "== ReactUI V2 $(date) =="

[ -f "$K/KPPMainApp.js.hbc.orig" ] || { echo "ERROR: hbc backup missing"; exit 1; }
[ -f "$K/patches_KPPMainApp.js.hbc.getcards-patched" ] || {
    echo "ERROR: patched hbc missing (push patches/... to $K/patches_...)"; exit 1; }
[ -x "$K/kppchevron" ] || { echo "ERROR: kppchevron missing"; exit 1; }

kill -9 $(pidof KPPMainApp) 2>/dev/null
kill $(pidof kppchevron) 2>/dev/null
# kill EVERY previous Juno instance: a new one is started per launch, and a
# stale instance's dead title-bar window swallows all taps (12 stacked once).
for p in $(ps -ef | grep "[J]unoStatusBarDriver" | awk '{print $2}'); do
    kill -9 "$p" 2>/dev/null
done
sleep 1

cp "$K/patches_KPPMainApp.js.hbc.getcards-patched" "$HBC_DIR/KPPMainApp.js.hbc"
printf "isKPPChromeEnabled=true\nchromeReleaseVersion=2\n" > /var/local/CHROME_CONFIG

# rnshim8: emits the HomeLoad card list into the V2 home (L3 path).
# Optional: only loaded when present.
PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so"
[ -f "$K/rnshim8.so" ] && PRELOAD="$PRELOAD:$K/rnshim8.so"

cd /app || exit 1
OPENSSL_armcap=1 \
LD_PRELOAD="$PRELOAD" \
LD_LIBRARY_PATH=/app/lib:/usr/lib \
DISPLAY=:0 setsid /app/bin/KPPMainApp >> "$K/run.log" 2>&1 < /dev/null &
sleep 12

# chevron overlay: tap -> configurePillState openedByTap
# Juno status bar (5.13.7 original): draws over the Java titleBar.
# Needs lipcfake (pill-state permission bridge + data name bridge).
DISPLAY=:0 nohup env LD_PRELOAD=$K/lipcfake.so OPENSSL_armcap=1 \
    LD_LIBRARY_PATH=/app/lib:/usr/lib \
    /app/bin/JunoStatusBarDriver >> "$K/junostatus.log" 2>&1 &

# keyboard helper: maps the on-screen keyboard when a text field takes focus
[ -f "$K/V2_KbHelper.sh" ] && ( sh "$K/V2_KbHelper.sh" >/dev/null 2>&1 & )

echo "kpp=$(pidof KPPMainApp) juno=$(pidof JunoStatusBarDriver)"
echo "RESULT: DONE"
