#!/bin/sh
# Name: Settings 5.16 jars (experimental, bind mount, reboot restores)
#
# Brings the 5.16 settings.jar (+ dependency jars) onto 5.12 so the Settings
# app renders with the 5.16 chrome.  ALL logging goes to /mnt/us/kpp (non-
# volatile) so a failed boot can still be diagnosed after the fact:
#   /mnt/us/kpp/settings516.log      this script's own log
#   /mnt/us/kpp/cvm_console.log      cvm stdout+stderr (framework console)
#
# Rollback: sh Settings516_Uninstall.sh, or just reboot.

L=/mnt/us/kpp/lib516settings
K=/mnt/us/kpp
LOG=$K/settings516.log
CVMLOG=$K/cvm_console.log

log() { echo "$(date) $1" >> "$LOG"; }

log "=== Settings516 install start ==="

# 1. bind-mount the jars
for j in settings settings-assets; do
    mount --bind $L/$j.jar /opt/amazon/ebook/booklet/$j.jar 2>/dev/null \
        && log "mounted booklet/$j.jar" || log "WARN mount booklet/$j.jar failed"
done
for j in kaf kafui displaycontroller app_utilities EInkKindleCurator \
         EInkFastMetricService MobileWeblabSdk utilities KindleJournalLib-1.0 \
         bookwizard kids; do
    mount --bind $L/$j.jar /opt/amazon/ebook/lib/$j.jar 2>/dev/null \
        && log "mounted lib/$j.jar" || log "WARN mount lib/$j.jar failed"
done
log "active mounts: $(grep -c lib516settings /proc/self/mountinfo)"

# 2. restart framework with cvm console captured to non-volatile storage
log "stopping framework"
/sbin/stop framework >> "$LOG" 2>&1
sleep 5

# capture cvm output: framework's upstart job inherits our redirected fds
log "starting framework (cvm console -> $CVMLOG)"
touch "$CVMLOG"
/sbin/start framework >> "$CVMLOG" 2>&1
sleep 30

log "cvm=$(pidof cvm) appmgrd=$(pidof appmgrd)"
log "=== Settings516 install done ==="
echo "install done, see $LOG and $CVMLOG"
