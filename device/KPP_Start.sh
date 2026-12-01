#!/bin/sh
# Name: KPP Start
# Author: Daniel
#
# Starts the KPP (React UI) chrome on top of the old Java home.
# Safe form: old home stays active underneath, no boot changes.
# Logs: /mnt/us/kpp/start.log and /mnt/us/kpp/run.log

K=/mnt/us/kpp
LOG=$K/start.log
mkdir -p "$K" 2>/dev/null
: > "$LOG" 2>/dev/null
exec >> "$LOG" 2>&1

echo "== KPP Start =="
echo "date: $(date)"

for p in $(pidof KPPMainApp 2>/dev/null) $(pidof KPPMainAppDaemon 2>/dev/null); do
  kill "$p" 2>/dev/null
done

# /app must exist as a directory (it is a bind mount to /mnt/us/kpp/app)
if [ ! -d /app ]; then
  mntroot rw >/dev/null 2>&1
  mkdir -p /app
  mntroot ro >/dev/null 2>&1
fi
grep -q ' /app ' /proc/mounts 2>/dev/null || mount --bind "$K/app" /app

# old home provides the content layer
lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
sleep 2

# chromeState 1 = raise chrome (KPP bottom bar appears); 0 = lower
lipc-set-prop -i com.lab126.winmgr chromeState 1 >/dev/null 2>&1

cd /app
[ -f "$K/activeview" ] || echo LEGACY_HOME > "$K/activeview"
LD_PRELOAD=$K/libgtkcompat.so:$K/lipcfake.so \
LD_LIBRARY_PATH=/app/lib:/usr/lib \
DISPLAY=:0 setsid /app/bin/KPPMainApp >> "$K/run.log" 2>&1 < /dev/null &
sleep 8

TOP="L:C_N:searchBar_A:kppTopChrome_KIWI:com.lab126.KPPMainApp_AKB:true_S:-1_SHOWT1:50_ID:system_HIDET1:50"
lipc-set-prop com.lab126.winmgr focusChrome "$TOP" >/dev/null 2>&1

# The old Java search bar sits exactly under the KPP top bar and eats taps.
# Unmap it so touches reach KPP's chrome.
OLD=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'searchBar_ID:system' | awk '{print $1}' | head -1)
if [ -n "$OLD" ] && [ -x "$K/xunmap" ]; then
  DISPLAY=:0 "$K/xunmap" "$OLD" >/dev/null 2>&1
fi

# The old Java home paints over the bottom 90px; clip it so the KPP bottom bar is visible.
HOMEW=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'application_ID:com.lab126.booklet.home' | awk '{print $1}' | head -1)
if [ -n "$HOMEW" ] && [ -x "$K/xshapeclip" ]; then
  DISPLAY=:0 "$K/xshapeclip" "$HOMEW" 600 614 >/dev/null 2>&1
fi

BOT=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppBottomChrome | awk '{print $1}' | head -1)
if [ -n "$BOT" ] && [ -x "$K/xmap3" ]; then
  DISPLAY=:0 "$K/xmap3" "$BOT" 0 710 600 90 >/dev/null 2>&1
fi

echo "kpp=$(pidof KPPMainApp 2>/dev/null) daemon=$(pidof KPPMainAppDaemon 2>/dev/null)"
echo "top=$TOP"
echo "oldJavaSearchBar=$OLD"
echo "bottom=$BOT"
echo "active=$(lipc-get-prop com.lab126.appmgrd activeApp 2>&1)"
echo "RESULT: DONE"
