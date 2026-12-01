#!/bin/sh
# Name: V2 Menu Guard
# Author: Daniel
#
# 5.12 port quirk: after the user opens another app (settings/browser/...) and
# returns, KPP stops receiving taps entirely — the 5.12 app/window lifecycle
# never resumes KPP's input path. Workaround: restart just the KPP process when
# the user is back on KPP (Juno status bar stays up).
#
# Single instance (pidfile). Polls com.lab126.appmgrd activeApp every 2 s.
# Log: /mnt/us/kpp/menuguard.log

K=/mnt/us/kpp
LOG=$K/menuguard.log
PIDF=$K/menuguard.pid

# ---- single instance ----
if [ -f "$PIDF" ]; then
    OLD=$(cat "$PIDF" 2>/dev/null)
    if [ -n "$OLD" ] && kill -0 "$OLD" 2>/dev/null; then
        exit 0
    fi
fi
echo $$ > "$PIDF"

OUTSIDE=0
GRACE_UNTIL=0

log() { echo "$(date '+%H:%M:%S') $*" >> "$LOG"; }

restart_kpp() {
    log "restarting KPP process"
    kill -9 $(pidof KPPMainApp) 2>/dev/null
    sleep 1
    PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so"
    [ -f "$K/rnshim8.so" ] && PRELOAD="$PRELOAD:$K/rnshim8.so"
    ( cd /app && OPENSSL_armcap=1 LD_PRELOAD="$PRELOAD" \
        LD_LIBRARY_PATH=/app/lib:/usr/lib DISPLAY=:0 \
        setsid /app/bin/KPPMainApp >> "$K/run.log" 2>&1 < /dev/null & )
}

while true; do
    APP=$(lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null)
    NOW=$(date +%s)

    case "$APP" in
        *KPPMainApp*|*booklet.home*|"")
            if [ "$OUTSIDE" = "1" ]; then
                OUTSIDE=0
                restart_kpp
                GRACE_UNTIL=$((NOW + 40))
            fi
            ;;
        *)
            if [ "$OUTSIDE" = "0" ] && [ "$NOW" -gt "$GRACE_UNTIL" ]; then
                OUTSIDE=1
                log "other app foreground: $APP"
            fi
            ;;
    esac

    sleep 2
done
