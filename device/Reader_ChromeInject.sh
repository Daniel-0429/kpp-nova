#!/bin/sh
# Name: Reader Chrome Inject (safe: no jar swaps, no framework restart)
#
# The 5.13.7/5.16 Java reader builds a `configureChrome` JSON and sends it to
# com.lab126.chromebar (KPPMainAppV2), which renders the modern KPP reader top
# bar.  5.12's reader does not emit it, so we send our own.
#
# Button JSON schema (recovered from 5.13.7 JSONUtils.class):
#   top level : {"appId":..., "source":..., "topNavBar":{"buttons":[...]}}
#               {"appId":..., "source":..., "secondaryButtons":{...}}
#   button    : id, uri (file://KPPUIChrome/<name>.svg), alignment,
#               label, state, handling ("system"|"notifyApp"), enabled
#
# KPP_* ids below are handled by V2 itself (same vocabulary as 5.16 Java reader).
# Icons are V2's own (58 SVGs in /app/KPPMainApp/res/KPPUIChrome/).
#
# usage:
#   Reader_ChromeInject.sh             send the rich payload once
#   Reader_ChromeInject.sh watch       re-send when the reader becomes foreground
#   Reader_ChromeInject.sh file.json   send a custom payload

K=/mnt/us/kpp

PAYLOAD='{"appId":"com.lab126.booklet.reader","source":"com.lab126.reader.KPPBridge","topNavBar":{"buttons":[{"id":"KPP_BACK","state":"","enabled":true,"handling":"system"},{"id":"KPP_INBOOK_SEARCH","state":"","enabled":true,"handling":"system"},{"id":"KPP_BOOKMARK","state":"","enabled":true,"handling":"system"},{"id":"KPP_NOTEBOOK","state":"","enabled":true,"handling":"system"},{"id":"KPP_QUICK_NOTE","state":"","enabled":true,"handling":"system"},{"id":"KPP_MORE","state":"","enabled":true,"handling":"system"}]}}'

send() {
    lipc-set-prop com.lab126.chromebar configureChrome "$1" 2>&1
    rc=$?
    echo "$(date) configureChrome rc=$rc payload=$1" >> "$K/reader_chrome.log"
    echo "sent rc=$rc"
}

case "$1" in
    watch)
        echo "watch mode: sending when com.lab126.booklet.reader is foreground"
        last=""
        while true; do
            app=$(LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)
            if [ "$app" = "com.lab126.booklet.reader" ] && [ "$last" != "$app" ]; then
                [ -f /mnt/us/kpp/reader_chrome.json ] && send "$(cat /mnt/us/kpp/reader_chrome.json)" || send "$PAYLOAD"
            fi
            last="$app"
            sleep 3
        done
        ;;
    "")
        send "$PAYLOAD"
        ;;
    *)
        if [ -f "$1" ]; then send "$(cat "$1")"; else send "$1"; fi
        ;;
esac
