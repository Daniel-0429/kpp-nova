#!/bin/sh
# Name: Start KPP Nova — one-tap launcher for KPP Nova.
#
# This is the friendly name / alias.  The engine script is Start_ReactUI.sh
# in the same directory (kept under its original name for compatibility with
# devices that already have it deployed as the library card).
#
# Usage (tap in the library, or run over SSH):
#   sh Start_KPPNova.sh            # start everything
#   sh Start_KPPNova.sh extract    # build app16/appmgr516 from this device
#   sh Start_KPPNova.sh stop       # stop and unmount
#   sh Start_KPPNova.sh status     # show what is running

case "$0" in
    */*) dir=${0%/*} ;;
    *)   dir=.       ;;
esac

exec sh "$dir/Start_ReactUI.sh" "$@"
