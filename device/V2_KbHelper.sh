#!/bin/sh
# Name: V2 Keyboard Helper
# Author: Daniel
#
# On the 5.12 port the keyboard daemon reports show=1 when a text field takes
# focus, but its window stays UnMapped (the winmgr map request never lands).
# Mapping it by hand works and typing then works normally, so this helper
# mirrors the daemon's intent: show=1 -> map, show=0 -> unmap.
#
# Single instance (pidfile). Log: /mnt/us/kpp/kbhelper.log

K=/mnt/us/kpp
LOG=$K/kbhelper.log
PIDF=$K/kbhelper.pid

if [ -f "$PIDF" ]; then
    OLD=$(cat "$PIDF" 2>/dev/null)
    [ -n "$OLD" ] && kill -0 "$OLD" 2>/dev/null && exit 0
fi
echo $$ > "$PIDF"

while true; do
    SHOW=$(lipc-get-prop -i com.lab126.keyboard show 2>/dev/null)
    H=$(lipc-get-prop -i com.lab126.keyboard height 2>/dev/null)
    [ -z "$H" ] && H=275

    W=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null \
        | grep 'L:KB_N:keyboard' | awk '{print $1}' | head -1)
    if [ -n "$W" ]; then
        MS=$(DISPLAY=:0 xwininfo -id "$W" -stats 2>/dev/null | grep -o 'Is[A-Za-z]*')
        if [ "$SHOW" = "1" ] && [ "$MS" = "IsUnMapped" ]; then
            DISPLAY=:0 "$K/xmap3" "$W" 0 $((800 - H)) 600 "$H" >/dev/null 2>&1
            echo "$(date '+%H:%M:%S') map kb h=$H" >> "$LOG"
        fi
        # never unmap: let the keyboard daemon close itself (unmapping made the
        # daemon latch show=0 and then refuse to re-show).
    fi
    sleep 1
done
