#!/bin/sh
# Reader jar incremental test helper (5.13.7 -> 5.12 bind-mount experiment)
# usage: reader_step.sh <jar> [<jar> ...]
# - rebuilds /mnt/us/kpp/liboverride from the CURRENT system lib dir
# - overlays only the named jars from /mnt/us/kpp/lib5137
# - starts a persistent logger (fw.log survives reboot because it is on /mnt/us)
# - restarts the Java framework
# Rollback: reboot (bind mount is not persistent)

K=/mnt/us/kpp
L=$K/liboverride
S=$K/lib5137
FWLOG=$K/fw.log

echo "=== step: $* ===" >> "$FWLOG"
date >> "$FWLOG"

umount /opt/amazon/ebook/lib 2>/dev/null
rm -rf "$L"; mkdir -p "$L"
cp -a /opt/amazon/ebook/lib/. "$L"/ 2>/dev/null

for j in "$@"; do
    if [ -f "$S/$j" ]; then
        cp -f "$S/$j" "$L/$j"
        echo "overlay $j" >> "$FWLOG"
    else
        echo "MISSING staged jar: $j" >> "$FWLOG"
    fi
done

echo "jars in override: $(ls "$L"/*.jar 2>/dev/null | wc -l)" >> "$FWLOG"

# capture framework messages across the restart (and across a crash reboot)
( tail -n 200 -f /var/log/messages > "$K/fw_live.log" 2>&1 & )

mount --bind "$L" /opt/amazon/ebook/lib
echo "mounted: $(grep -c liboverride /proc/mounts)" >> "$FWLOG"

/sbin/stop framework 2>/dev/null
sleep 4
/sbin/start framework 2>/dev/null

sleep 40
echo "cvm=$(pidof cvm)" >> "$FWLOG"
echo "framework: $(/sbin/initctl status framework 2>/dev/null | head -1)" >> "$FWLOG"
