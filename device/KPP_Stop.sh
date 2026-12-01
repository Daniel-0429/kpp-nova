#!/bin/sh
# Name: KPP Stop
# Author: Daniel
#
# Stops KPP/KPP daemon and restores the old Java home.
# Does not unmount /app or change appreg.

K=/mnt/us/kpp
printf '== KPP Stop ==\n%s\n' "$(date)" >> "$K/status.log" 2>/dev/null

for p in $(pidof KPPMainApp 2>/dev/null) $(pidof KPPMainAppDaemon 2>/dev/null); do
  kill "$p" 2>/dev/null
done

lipc-set-prop -i com.lab126.winmgr chromeState 0 >/dev/null 2>&1
lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1

# restore the old Java search bar that K7 start unmapped
OLD=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'searchBar_ID:system' | awk '{print $1}' | head -1)
if [ -n "$OLD" ] && [ -x "$K/xmap3" ]; then
  DISPLAY=:0 "$K/xmap3" "$OLD" 0 32 600 59 >/dev/null 2>&1
fi

echo "stopped: kpp=$(pidof KPPMainApp 2>/dev/null) active=$(lipc-get-prop com.lab126.appmgrd activeApp 2>&1)" >> "$K/status.log" 2>/dev/null
