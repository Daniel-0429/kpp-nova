#!/bin/sh
# Name: ReactUI On
# Author: Daniel
#
# Starts the ported 5.13.7 KPP chrome (new top search bar + Home/Library
# bottom bar) on top of the stock 5.12 Java home, which keeps providing the
# content.  Bottom-bar taps reach the legacy home through the lipcfake.so
# LD_PRELOAD shim, so no extra touch daemon is needed.
#
# Safe by design: no boot changes, no writes to the system partition
# (/app is a bind mount to /mnt/us/kpp/app).  Run "ReactUI Off" to undo.
#
# NOTE: meant for the Home screen.  If you open a book while this is active,
# the reader still works (its own top/footer bars re-assert via chromeState),
# but for the cleanest stock reader experience run ReactUI Off first.
# Log: /mnt/us/kpp/reactui_on.log

K=/mnt/us/kpp
LOG=$K/reactui_on.log
mkdir -p "$K" 2>/dev/null
: > "$LOG" 2>/dev/null
exec >> "$LOG" 2>&1
echo "== ReactUI On $(date) =="

if [ ! -x "$K/app/bin/KPPMainApp" ]; then
  echo "ERROR: KPP app not found under $K/app"
  echo "RESULT: FAILED"
  exit 1
fi

# V2 experiments swap in a patched JS bundle; V1 needs the original back.
if [ -f "$K/KPPMainApp.js.hbc.orig" ]; then
  cp "$K/KPPMainApp.js.hbc.orig" "$K/app/KPPMainApp/js/KPPMainApp.js.hbc"
fi

# /app must exist as a directory; it is a bind mount to the user partition.
if [ ! -d /app ]; then
  mntroot rw >/dev/null 2>&1
  mkdir -p /app
  mntroot ro >/dev/null 2>&1
fi
grep -q ' /app ' /proc/mounts 2>/dev/null || mount --bind "$K/app" /app

# The old Java home has to run underneath AND be the active app.  If the
# script is launched from Kterm/launcher, the chrome layer belongs to the
# launcher and KPP renders as a white strip; force the home to the front
# and wait until appmgrd confirms it.
if ! DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep -q 'application_ID:com.lab126.booklet.home'; then
  lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
  sleep 3
fi
lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
i=0
while [ "$i" -lt 10 ]; do
  A=$(lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null)
  [ "$A" = "com.lab126.booklet.home" ] && break
  sleep 1
  i=$((i+1))
done
echo "pre-kpp active=$A"
if [ "$A" != "com.lab126.booklet.home" ]; then
  echo "ERROR: could not bring the legacy home to the front (active=$A)"
  echo "RESULT: FAILED"
  exit 1
fi

# Default legacy view reported to the KPP navigation shim.
[ -f "$K/activeview" ] || echo LEGACY_HOME > "$K/activeview"

# (Re)start KPP with the GTK compat shim + the lipc navigation shim.
for p in $(pidof KPPMainApp 2>/dev/null) $(pidof KPPMainAppDaemon 2>/dev/null); do
  kill "$p" 2>/dev/null
done
sleep 1

cd /app || exit 1
LD_PRELOAD=$K/libgtkcompat.so:$K/lipcfake.so \
LD_LIBRARY_PATH=/app/lib:/usr/lib \
DISPLAY=:0 setsid /app/bin/KPPMainApp >> "$K/run.log" 2>&1 < /dev/null &
sleep 8

# Raise the chrome layer and give the KPP top bar the chrome focus.
lipc-set-prop -i com.lab126.winmgr chromeState 1 >/dev/null 2>&1
TOP="L:C_N:searchBar_A:kppTopChrome_KIWI:com.lab126.KPPMainApp_AKB:true_S:-1_SHOWT1:50_ID:system_HIDET1:50"
lipc-set-prop com.lab126.winmgr focusChrome "$TOP" >/dev/null 2>&1

# Focus must belong to the home; if a launcher (e.g. Kterm) grabbed it,
# the KPP chrome renders blank.
A=$(lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null)
if [ "$A" != "com.lab126.booklet.home" ]; then
  lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
  sleep 3
fi

# The old Java search bar sits exactly under the KPP top bar and eats taps.
OLD=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'searchBar_ID:system' | awk '{print $1}' | head -1)
if [ -n "$OLD" ]; then
  DISPLAY=:0 "$K/xunmap" "$OLD" >/dev/null 2>&1
fi

# The old home paints over the bottom 90px; clip it so the KPP bottom bar shows.
HOMEW=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'application_ID:com.lab126.booklet.home' | awk '{print $1}' | head -1)
if [ -n "$HOMEW" ]; then
  DISPLAY=:0 "$K/xshapeclip" "$HOMEW" 600 614 >/dev/null 2>&1
fi

# Bounce chromeState so the bottom bar is actually laid out, then place it.
lipc-set-prop -i com.lab126.winmgr chromeState 0 >/dev/null 2>&1
sleep 1
lipc-set-prop -i com.lab126.winmgr chromeState 1 >/dev/null 2>&1
sleep 2

BOT=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppBottomChrome | awk '{print $1}' | head -1)
if [ -n "$BOT" ]; then
  DISPLAY=:0 "$K/xmap3" "$BOT" 0 710 600 90 >/dev/null 2>&1
  DISPLAY=:0 "$K/xraise" "$BOT" >/dev/null 2>&1
fi

# Keep the chrome visible when the old Java UI switches views / drops chrome.
rm -f "$K/watchdog.pid"
# Kill any previous watchdog first (idempotent start)
for P in $(pidof ReactUI_Watchdog.sh); do [ "$P" != "$$" ] && kill "$P" 2>/dev/null; done
sleep 1
rm -f "$K/watchdog.pid"
sh "$K/ReactUI_Watchdog.sh" >/dev/null 2>&1 &
echo "watchdog=$(cat "$K/watchdog.pid" 2>/dev/null)"

echo "kpp=$(pidof KPPMainApp 2>/dev/null) active=$(lipc-get-prop com.lab126.appmgrd activeApp 2>&1)"
echo "oldSearchBar=$OLD home=$HOMEW bottom=$BOT"
echo "RESULT: DONE"
