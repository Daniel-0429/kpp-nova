#!/bin/sh
# Name: V2 Chrome Guard
# Keeps the legacy Java chrome bars (titleBar_ID:system / searchBar_ID:system)
# hidden while the 5.16 KPP app is foreground, and restores them the moment a
# Java app (reader/settings/...) becomes active -- those shared bars are the
# only top bar Java apps have.
K=/mnt/us/kpp
while true; do
    APP=$(LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)
    if [ "$APP" = "com.lab126.KPPMainApp" ]; then
        for w in $(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
                   grep -E 'titleBar_ID:system|searchBar_ID:system' | awk '{print $1}'); do
            DISPLAY=:0 "$K/xunmap" "$w" >/dev/null 2>&1
        done
    else
        for w in $(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
                   grep 'titleBar_ID:system' | awk '{print $1}'); do
            DISPLAY=:0 "$K/xmap3" "$w" 0 0 600 32 >/dev/null 2>&1
        done
        for w in $(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
                   grep 'searchBar_ID:system' | awk '{print $1}'); do
            DISPLAY=:0 "$K/xmap3" "$w" 0 32 600 59 >/dev/null 2>&1
        done
    fi
    sleep 2
done
