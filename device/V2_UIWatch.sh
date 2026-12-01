#!/bin/sh
# Name: V2 UI Watch — auto reader-mode injection
#
# Watches appmgrd activeApp.  When a book opens it runs V2_ReaderMode.sh
# (restart V2 so it restores the injected reader chrome).  When it returns to
# the KPP home it restores the home bottom bar.
#
# Requires the normal setup to be in place (ReactUI_V2_16.sh has run), because
# V2_ReaderMode only relaunches V2; it does not mount app16/appmgrd.
#
# Run: setsid sh /mnt/us/kpp/V2_UIWatch.sh &

K=/mnt/us/kpp
PIDF=$K/uiwatch.pid
LOG=$K/uiwatch.log

if [ -f "$PIDF" ] && kill -0 "$(cat "$PIDF" 2>/dev/null)" 2>/dev/null; then
    echo "already running: $(cat "$PIDF")"
    exit 0
fi
echo $$ > "$PIDF"

last=""
run_reader_mode() {
    setsid sh "$K/V2_ReaderMode.sh" >> "$LOG" 2>&1 < /dev/null &
}

home_layout() {
    # remove the reader-only hotspots
    kill -9 $(cat "$K/xhotspots.pid" 2>/dev/null) 2>/dev/null
    kill -9 $(pidof xhotspots) 2>/dev/null
    rm -f "$K/xhotspots.pid" "$K/xexitbtn.pid"

    # home bottom tab bar: always put it back at the bottom
    B=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppBottomChrome | awk '{print $1}' | head -1)
    if [ -n "$B" ]; then
        DISPLAY=:0 "$K/xmap3" "$B" 0 710 600 90 >/dev/null 2>&1
        DISPLAY=:0 "$K/xraise" "$B" >/dev/null 2>&1
    fi

    # top chrome (Search Kindle bar) must be visible again after reader mode
    T=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep kppTopChrome | awk '{print $1}' | head -1)
    if [ -n "$T" ]; then
        DISPLAY=:0 "$K/xmap" "$T" 0 56 600 64 >/dev/null 2>&1
        DISPLAY=:0 "$K/xraise" "$T" >/dev/null 2>&1
    fi

    # status bar on top of everything
    J=$(DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep JunoStatusBarWindow | awk '{print $1}' | head -1)
    [ -n "$J" ] && DISPLAY=:0 "$K/xraise" "$J" >/dev/null 2>&1
}

while true; do
    app=$(LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)
    if [ "$app" != "$last" ]; then
        echo "$(date) activeApp: $last -> $app" >> "$LOG"
        case "$app" in
            com.lab126.booklet.reader)
                [ -n "$(pidof KPPMainAppV2)" ] && run_reader_mode
                ;;
            *)
                # any other app (settings, store, home): hotspots must go --
                # they would swallow that app's toolbar taps and, if V2
                # restarts while they exist, the reader chrome gets restored
                # over a non-reader app.
                kill -9 $(cat "$K/xhotspots.pid" 2>/dev/null) 2>/dev/null
                kill -9 $(pidof xhotspots) 2>/dev/null
                rm -f "$K/xhotspots.pid"
                [ "$app" = "com.lab126.KPPMainApp" ] && home_layout
                ;;
        esac
        last="$app"
    fi
    sleep 2
done
