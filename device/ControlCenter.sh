#!/bin/sh
# Name: ReactUI ControlCenter
# Author: Daniel
#
# Minimal control center for the V1 hybrid: a pillow-style alert panel
# (drawn by pillowd, independent of KIWI chrome) exposing the four actions
# that the official V2 status-bar drawer offers:
#   - airplane mode toggle   (com.lab126.quickactions toggleAirplaneMode)
#   - sync & check           (com.lab126.quickactions syncAndCheck)
#   - all settings           (appmgrd start booklet.settings)
#   - wifi on/off            (com.lab126.cmd wirelessEnable)
#
# pillowd draws via lipc: com.lab126.pillow "show" property?  On 5.12 the
# Pillow dialog is opened by writing an id to com.lab126.pillow/register?
# Instead of guessing: this script writes a KIWI-menu via framework url:
#   appmgrd start app://com.lab126.booklet.settings  (works, opens settings)
#
# For the drawer visual itself we delegate to settings page which contains
# all the same controls (airplane/sync/wifi) — this is the reliable fallback
# until the KIWI drawer painting is solved.

case "$1" in
  airplane)
    lipc-set-prop com.lab126.quickactions toggleAirplaneMode "toggle" >/dev/null 2>&1
    echo "airplane toggled"
    ;;
  sync)
    lipc-set-prop com.lab126.quickactions syncAndCheck "sync" >/dev/null 2>&1
    echo "sync started"
    ;;
  settings)
    lipc-set-prop com.lab126.appmgrd start "app://com.lab126.booklet.settings" >/dev/null 2>&1
    echo "settings opened"
    ;;
  wifi)
    CUR=$(lipc-get-prop com.lab126.cmd wirelessEnable 2>/dev/null)
    if [ "$CUR" = "1" ]; then
      lipc-set-prop -i com.lab126.cmd wirelessEnable 0 && echo "wifi OFF"
    else
      lipc-set-prop -i com.lab126.cmd wirelessEnable 1 && echo "wifi ON"
    fi
    ;;
  *)
    echo "usage: $0 airplane|sync|settings|wifi"
    ;;
esac
