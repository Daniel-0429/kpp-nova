#!/bin/sh
# Name: ReactUI Off
# Author: Daniel
#
# Restores the stock 5.12 UI completely:
#   - stops the ported KPP chrome
#   - brings back the old Java search bar (top bar) using xmapshow
#   - removes the shape clip from the home window
#   - re-asserts the chrome layer so the system bars (titleBar / searchBar)
#     are re-laid-out by winmgr
# Works from Home AND from inside a book (the reader's top/footer bars are
# KIWI chrome windows and come back with the chromeState bounce).
# Nothing on the system partition is touched; a reboot also restores this.
# Log: /mnt/us/kpp/reactui_off.log

K=/mnt/us/kpp
LOG=$K/reactui_off.log
mkdir -p "$K" 2>/dev/null
: > "$LOG" 2>/dev/null
exec >> "$LOG" 2>&1
echo "== ReactUI Off $(date) =="

for p in $(pidof KPPMainApp 2>/dev/null) $(pidof KPPMainAppDaemon 2>/dev/null) $(pidof touchd 2>/dev/null); do
  kill "$p" 2>/dev/null
done
# stop the watchdog first (it reads the pidfile as its stop flag)
rm -f "$K/watchdog.pid"
WPID=$(cat "$K/watchdog.pid" 2>/dev/null)
[ -f "$K/watchdog.pid" ] || kill "$(cat "$K/watchdog.pid2" 2>/dev/null)" 2>/dev/null
sleep 1
# kill any leftover watchdog shell
for p in $(ps | grep -i "ReactUI_Watchdog" | grep -v grep | awk '{print $1}'); do
  kill "$p" 2>/dev/null
done
sleep 1

TREE=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null)

# 1) Remove the 600x614 clip we put on whatever app window is active
#    (home or reader).
for W in $(echo "$TREE" | grep 'N:application_ID:' | awk '{print $1}'); do
  [ -x "$K/xshapeclip" ] && DISPLAY=:0 "$K/xshapeclip" "$W" 600 800 >/dev/null 2>&1
  echo "unclipped $W"
done

# 2) Re-map every system chrome bar that ReactUI On may have unmapped.
#    xmapshow only does XMapRaised, so it never crashes and never moves windows.
SB=$(echo "$TREE" | grep 'searchBar_ID:system' | awk '{print $1}' | head -1)
TB=$(echo "$TREE" | grep 'titleBar_ID:system'  | awk '{print $1}' | head -1)
for W in "$SB" "$TB"; do
  if [ -n "$W" ] && [ -x "$K/xmapshow" ]; then
    DISPLAY=:0 "$K/xmapshow" "$W" >/dev/null 2>&1
    echo "remapped $W"
  fi
done

# 3) Re-assert the chrome layer so KIWI re-lays-out all bars (also restores
#    the reader top/footer bars if this is run inside a book).
lipc-set-prop -i com.lab126.winmgr chromeState 0 >/dev/null 2>&1
sleep 1
lipc-set-prop -i com.lab126.winmgr chromeState 1 >/dev/null 2>&1
sleep 2

# 4) Make sure the search bar sits above the KPP top chrome leftovers.
if [ -n "$SB" ] && [ -x "$K/xraise" ]; then
  DISPLAY=:0 "$K/xraise" "$SB" >/dev/null 2>&1
fi

echo "kpp=$(pidof KPPMainApp 2>/dev/null) active=$(lipc-get-prop com.lab126.appmgrd activeApp 2>&1)"
echo "RESULT: DONE"
