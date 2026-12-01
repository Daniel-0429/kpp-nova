#!/bin/sh
# Name: V2 Restart (tap when taps stop working)
# Author: Daniel
#
# 5.12 port quirk: after opening another app (settings/browser/...) and coming
# back, KPP stops receiving taps (the 5.12 app lifecycle never resumes its input
# path). Restarting only the KPP process restores everything; the Juno status
# bar and the window layout stay as they are.
#
# Takes ~10 s. Nothing else is touched.

K=/mnt/us/kpp
LOG=$K/restart.log

echo "== restart $(date) ==" >> "$LOG"

kill -9 $(pidof KPPMainApp) 2>/dev/null
sleep 1

PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so"
[ -f "$K/rnshim8.so" ] && PRELOAD="$PRELOAD:$K/rnshim8.so"

cd /app || exit 1
OPENSSL_armcap=1 LD_PRELOAD="$PRELOAD" \
LD_LIBRARY_PATH=/app/lib:/usr/lib DISPLAY=:0 \
setsid /app/bin/KPPMainApp >> "$K/run.log" 2>&1 < /dev/null &

sleep 12
echo "kpp=$(pidof KPPMainApp)" >> "$LOG"
eips -f 1 "KPP restarted: $(pidof KPPMainApp)"
