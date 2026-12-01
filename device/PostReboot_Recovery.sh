#!/bin/sh
# Name: Post-reboot recovery — safe state after a crash/reboot
#
# Run this after the device has rebooted (all bind mounts are gone, so the
# system is back to stock 5.12).  It restores the ReactUI V2 environment and
# verifies the framework is healthy, WITHOUT any of the experimental 5.16
# settings jars (those caused the crash and stay unmounted after reboot).
#
# Safe to run any time; idempotent.

K=/mnt/us/kpp
LOG=$K/recovery.log
echo "=== post-reboot recovery $(date) ===" >> "$LOG"

# 1. confirm we're clean (no experimental mounts)
M=$(grep -c lib516settings /proc/self/mountinfo)
echo "experimental mounts: $M (want 0)" >> "$LOG"
if [ "$M" != "0" ]; then
    for m in $(grep lib516settings /proc/self/mountinfo | awk '{print $5}'); do
        umount "$m" 2>/dev/null
    done
fi

# 2. framework health
echo "cvm=$(pidof cvm) framework=$(initctl status framework 2>/dev/null | head -1)" >> "$LOG"

# 3. bring up V2 as usual (detaches itself, fail-safe)
setsid sh "$K/ReactUI_V2_16.sh" >/dev/null 2>&1 < /dev/null &
sleep 50
echo "v2=$(pidof KPPMainAppV2) juno=$(pidof JunoStatusBarDriver)" >> "$LOG"
echo "activeApp=$(lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null | head -1)" >> "$LOG"

# 4. auto-start the UI watcher (reader-mode injection)
setsid sh "$K/V2_UIWatch.sh" >/dev/null 2>&1 < /dev/null &

echo "=== recovery done ===" >> "$LOG"
tail -8 "$LOG"
