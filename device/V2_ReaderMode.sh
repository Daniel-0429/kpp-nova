#!/bin/sh
# Name: V2 Reader Mode (fast, non-blocking)
#
# Called while a book is open.  The stock 5.12 Java reader has no KPP chrome, so
# we restart KPPMainAppV2 in the reader's context: at startup V2 restores
# com.lab126.chromebar/lastChromeConfig, which lipcfake serves from
# /mnt/us/kpp/reader_chrome.json.  Result: the 5.16 reader toolbar.
#
# The reader itself is already usable when this runs, so everything here is done
# in the background: the book opens immediately and the toolbar appears a few
# seconds later (or instantly on a tap near the top edge).
#
# Facts learned by testing (do not "simplify" these away):
#  * reader_chrome.json must keep a non-empty inBookButtonsConfig, otherwise V2
#    renders no toolbar at all and logs nothing.
#  * the toolbar only becomes visible when the reader shows its chrome, i.e. a
#    tap just under the status bar.  y=8 opens Juno's quick-settings panel.
#  * do NOT xmap3/xredraw appToolBar: V2 will not repaint it.
#  * leaving a book needs `appmgrd close 1`; KPP buttons cannot drive the 5.12
#    Java reader.  xexitbtn is an InputOnly tap zone over "Home" that runs it.

K=/mnt/us/kpp
LOG=$K/reader_mode.log
echo "== V2 Reader Mode $(date) ==" >> "$LOG"

[ "$(LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)" = "com.lab126.booklet.reader" ] \
    || { echo "not in reader, abort" >> "$LOG"; exit 1; }

# drop the previous hotspots first (they must not linger on the home screen)
kill -9 $(cat "$K/xhotspots.pid" 2>/dev/null) 2>/dev/null
kill -9 $(pidof xhotspots) 2>/dev/null
rm -f "$K/xhotspots.pid"

kill -9 $(pidof KPPMainAppV2) 2>/dev/null

cd /app || exit 1
LD_LIBRARY_PATH=/app/lib:/usr/lib \
OPENSSL_armcap=1 \
LD_PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so" \
DISPLAY=:0 \
setsid /app/bin/KPPMainAppV2 >> "$K/run16.log" 2>&1 < /dev/null &

# wait for the secondary chrome window (V2 boot ~8-10s)
i=0
A=""
while [ $i -lt 25 ]; do
    sleep 1
    A=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep appToolBar | awk '{print $1}' | head -1)
    [ -n "$A" ] && break
    i=$((i+1))
done
echo "v2=$(pidof KPPMainAppV2) appToolBar=$A (waited ${i}s)" >> "$LOG"
[ -n "$A" ] || exit 1

# home-only chrome must not sit on top of the reader
for w in $(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
           grep -E 'kppBottomChrome|kppFullScreenSearch' | awk '{print $1}'); do
    DISPLAY=:0 "$K/xunmap" "$w" >/dev/null 2>&1
done

# reveal: tap just below the status bar (immersive show), then force Juno
# back on top: the reader's full-screen refresh wipes the whole framebuffer,
# so the status bar needs an explicit re-map/redraw, not just a raise.
DISPLAY=:0 "$K/xtap" 300 62 >/dev/null 2>&1
sleep 1
J=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep JunoStatusBarWindow | awk '{print $1}' | head -1)
if [ -n "$J" ]; then
    DISPLAY=:0 "$K/xredraw" "$J" >/dev/null 2>&1
    DISPLAY=:0 "$K/xraise" "$J" >/dev/null 2>&1
fi

# InputOnly hotspots over the KPP toolbar buttons: back=Aa=goto=bookmark all
# re-dispatch to the Java reader's own toolbar (the only working entry points)
DISPLAY=:0 setsid "$K/xhotspots" < /dev/null > /dev/null 2>&1 &
echo $! > "$K/xhotspots.pid"
echo "ready: toolbar revealed, hotspots $(cat "$K/xhotspots.pid")" >> "$LOG"
echo "DONE"
