#!/bin/sh
# Roll back the 5.16 settings jars and restart framework.  A reboot also works.
LOG=/mnt/us/kpp/settings516.log
log() { echo "$(date) $1" >> "$LOG"; }
log "=== Settings516 uninstall ==="
for j in settings settings-assets; do
    umount /opt/amazon/ebook/booklet/$j.jar 2>/dev/null && log "unmounted $j.jar"
done
for j in kaf kafui displaycontroller app_utilities EInkKindleCurator \
         EInkFastMetricService MobileWeblabSdk utilities KindleJournalLib-1.0 \
         bookwizard kids; do
    umount /opt/amazon/ebook/lib/$j.jar 2>/dev/null && log "unmounted $j.jar"
done
log "remaining: $(grep -c lib516settings /proc/self/mountinfo)"
/sbin/stop framework >> "$LOG" 2>&1
sleep 5
/sbin/start framework >> "$LOG" 2>&1
sleep 30
log "cvm=$(pidof cvm)"
echo "uninstall done"
