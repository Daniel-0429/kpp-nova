#!/bin/sh
# Name: KPP Action
# Author: Daniel
#
# Switches the old Java home between Home and Library, then puts the KPP
# bottom bar back on top (the view switch raises the home window over it).
#
# The `go` property payload is "<id>:<uri>".  The booklet framework splits on
# the first ':' and calls Booklet.start(URI) with the rest.  The id "test"
# means "do not report a goresult", which is exactly what we want.
#
# usage: KPP_Action.sh home|library|<full app://... uri>

K=/mnt/us/kpp
case "$1" in
  home)    URI="app://com.lab126.booklet.home?viewRequest=VIEW_REQUEST_HOME" ;;
  library) URI="app://com.lab126.booklet.home?viewRequest=VIEW_REQUEST_ID_LIBRARY" ;;
  "")      echo "usage: $0 home|library|<uri>"; exit 2 ;;
  *)       URI="$1" ;;
esac

lipc-set-prop com.lab126.booklet.home go "test:$URI" 2>/dev/null

sleep 1

HOMEW=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep 'application_ID:com.lab126.booklet.home' | awk '{print $1}' | head -1)
BOT=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppBottomChrome | awk '{print $1}' | head -1)

[ -n "$HOMEW" ] && DISPLAY=:0 "$K/xshapeclip" "$HOMEW" 600 614 >/dev/null 2>&1
[ -n "$BOT" ] && DISPLAY=:0 "$K/xraise" "$BOT" >/dev/null 2>&1

echo "$(date) uri=$URI home=$HOMEW bot=$BOT" >> "$K/action.log"
