#!/bin/sh
# Name: Settings516 Round J — preflight checklist (run BEFORE mounting)
#
# Round I failed because 5.12 lacks mount points for 5 new jars (curator/kms/
# weblab/kids/bookwizard). Round J adds placeholder mounts for those AND the
# full stack. But first, run this to review what changed vs the last crash.
#
# Crash history (all logged in /mnt/us/kpp/settings516.log + cvm_console.log):
#   A: 5.16 utilities alone            -> Log.sk NoSuchMethod
#   B: gutted utilities (no log pkg)   -> Log ClassNotFoundException
#   C: hybrid Log class                -> LogSystem.sn NoSuchMethod
#   D: 5.12.2.2 Log.class only         -> Log.vt NoSuchMethod (5.16 callers!)
#   E: whole 5.12.2.2 log package      -> Log.vt still missing (v5 built wrong?)
#   F: + 5.16 portability-impl         -> LipcImpl.postEvent0 4-arg missing
#   I: + liblipcjni 5.16 + placeholders, but 5 new jars had no mount point
#      -> framework died again (which error? check log after reboot)
#
# Round J = full stack, 16 mounts, all jars resolvable (static check passed
# with bookwizard from booklet + placeholders for the 5 new jars).
#
# After reboot: sh Settings516_RoundJ.sh

K=/mnt/us/kpp
L=$K/lib516settings
LOG=$K/settings516.log
CVMLOG=$K/cvm_console.log
log() { echo "$(date) $1" >> "$LOG"; }

echo "=== Round J $(date) ===" >> "$LOG"

# sanity: device must be clean (rebooted, no stale mounts)
M=$(grep -c lib516settings /proc/self/mountinfo)
log "pre-existing mounts: $M (want 0)"
[ "$M" != "0" ] && { log "stale mounts present, abort"; exit 1; }

# mount core stack
mount --bind $L/settings.jar /opt/amazon/ebook/booklet/settings.jar && log "ok settings"
mount --bind $L/settings-assets.jar /opt/amazon/ebook/booklet/settings-assets.jar && log "ok settings-assets"
for j in kaf kafui displaycontroller app_utilities utilities portability portability-impl; do
    mount --bind $L/$j.jar /opt/amazon/ebook/lib/$j.jar && log "ok $j"
done
mount --bind $L/liblipcjni_516.so /usr/java/lib/liblipcjni.so.1.0 && log "ok liblipcjni"

# placeholder mounts for the 5 new jars (5.12 has no same-name file)
mount --bind $L/EInkKindleCurator.jar /opt/amazon/ebook/lib/DeviceEngagementMetrics.jar && log "ok curator->DEM"
mount --bind $L/EInkFastMetricService.jar /opt/amazon/ebook/lib/EInkKMS.jar && log "ok fastmetrics->KMS"
mount --bind $L/MobileWeblabSdk.jar /opt/amazon/ebook/lib/KWISClientInterface.jar && log "ok weblab->KWIS"
mount --bind $L/kids.jar /opt/amazon/ebook/lib/EndActions.jar && log "ok kids->EndActions"
mount --bind $L/bookwizard.jar /opt/amazon/ebook/lib/AutoMarkAsRead.jar && log "ok bookwizard->AMAR"

log "total mounts: $(grep -c lib516settings /proc/self/mountinfo)"

# restart framework, capture cvm console
/sbin/stop framework >> "$LOG" 2>&1
sleep 5
/sbin/start framework >> "$CVMLOG" 2>&1
sleep 40
log "cvm=$(pidof cvm)"
log "--- last errors ---"
grep -aE "BundleException|NoSuchMethodError|ClassNotFoundException" /var/log/messages | tail -4 | cut -c1-170 >> "$LOG"
echo "done; check $LOG and $CVMLOG"
