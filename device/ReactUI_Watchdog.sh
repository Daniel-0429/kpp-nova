#!/bin/sh
# Name: ReactUI Watchdog
# Author: Daniel
#
# Keeps the KPP hybrid chrome visible.  When the old Java UI switches views
# (Home <-> Library) or a menu opens, it drops chromeState to 0 and the KPP
# bottom/top bar disappears or gets covered.  This loop detects that and
# restores: chromeState=1, re-clip the active app window, re-raise the bars.
#
# Started by ReactUI_On.sh; stopped by ReactUI_Off.sh (pidfile).

K=/mnt/us/kpp
LOG=$K/watchdog.log
# single-instance guard: pidfile + kill -0 check
if [ -f "$K/watchdog.pid" ]; then
  OPID=$(cat "$K/watchdog.pid" 2>/dev/null)
  [ -n "$OPID" ] && kill -0 "$OPID" 2>/dev/null && exit 0
fi
: > "$LOG" 2>/dev/null
echo $$ > "$K/watchdog.pid"
exec >> "$LOG" 2>&1
echo "== watchdog start $(date) =="

while [ -f "$K/watchdog.pid" ]; do
  sleep 2

  # only run while KPP is alive
  [ -n "$(pidof KPPMainApp 2>/dev/null)" ] || continue

  CS=$(lipc-get-prop com.lab126.winmgr chromeState 2>/dev/null)
  BOT=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppBottomChrome | awk '{print $1}' | head -1)
  [ -n "$BOT" ] || continue
  VIEWABLE=$(DISPLAY=:0 xwininfo -id "$BOT" 2>/dev/null | grep -c IsViewable)
  BOTY=$(DISPLAY=:0 xwininfo -id "$BOT" 2>/dev/null | awk '/Absolute upper-left Y/{print $4}')

  # Active app window (home, library view or reader)
  APPW=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'N:application_ID:com.lab126' | awk '{print $1}' | head -1)

  NEED=0
  [ "$CS" != "1" ] && NEED=1
  [ "$BOTY" != "710" ] && NEED=1
  # reader is exempt: stock reader chrome takes over there
  ACTIVE=$(lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null)
  case "$ACTIVE" in
    com.lab126.booklet.reader) continue ;;
  esac
  # clip check: if app window covers full height, re-clip
  H=$(DISPLAY=:0 xwininfo -id "$APPW" 2>/dev/null | awk '/Height/{print $2}')
  if [ "$H" = "704" ] || [ "$H" = "800" ]; then
    CLIPPED=$(DISPLAY=:0 xwininfo -id "$APPW" 2>/dev/null | grep -c "Bounding")
    [ "$CLIPPED" = "0" ] && NEED=1
  fi

  if [ "$NEED" = "1" ]; then
    echo "$(date) restore: cs=$CS bot=$BOT y=$BOTY app=$APPW h=$H active=$ACTIVE"
    lipc-set-prop -i com.lab126.winmgr chromeState 1 >/dev/null 2>&1
    sleep 1
    [ -n "$APPW" ] && DISPLAY=:0 "$K/xshapeclip" "$APPW" 600 614 >/dev/null 2>&1
    DISPLAY=:0 "$K/xmap3" "$BOT" 0 710 600 90 >/dev/null 2>&1
    DISPLAY=:0 "$K/xraise" "$BOT" >/dev/null 2>&1
    SB=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'searchBar_ID:system' | awk '{print $1}' | head -1)
    [ -n "$SB" ] && DISPLAY=:0 "$K/xunmap" "$SB" >/dev/null 2>&1
    TOP="L:C_N:searchBar_A:kppTopChrome_KIWI:com.lab126.KPPMainApp_AKB:true_S:-1_SHOWT1:50_ID:system_HIDET1:50"
    lipc-set-prop com.lab126.winmgr focusChrome "$TOP" >/dev/null 2>&1
  fi
done
echo "== watchdog exit $(date) =="
