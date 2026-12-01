#!/bin/sh
# Name: KPP Refresh
# Author: Daniel
#
# Re-shows the KPP bottom bar after the old Java home scrolled (which hides it).
# Also re-clips the old home window so it does not paint over the bottom 90px.

K=/mnt/us/kpp
HOME=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'application_ID:com.lab126.booklet.home' | awk '{print $1}' | head -1)
BOT=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppBottomChrome | awk '{print $1}' | head -1)

if [ -n "$HOME" ] && [ -x "$K/xshapeclip" ]; then
  DISPLAY=:0 "$K/xshapeclip" "$HOME" 600 614 >/dev/null 2>&1
fi
lipc-set-prop -i com.lab126.winmgr chromeState 0 >/dev/null 2>&1
sleep 1
lipc-set-prop -i com.lab126.winmgr chromeState 1 >/dev/null 2>&1
sleep 2
if [ -n "$BOT" ] && [ -x "$K/xmap3" ]; then
  DISPLAY=:0 "$K/xmap3" "$BOT" 0 710 600 90 >/dev/null 2>&1
  DISPLAY=:0 "$K/xraise" "$BOT" >/dev/null 2>&1
fi
echo "refreshed: home=$HOME bot=$BOT" >> "$K/status.log" 2>/dev/null
