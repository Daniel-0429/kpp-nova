#!/bin/sh
# Name: Reader 5.13.7 jars — uninstall (restore stock 5.12 reader)
#
# Unmounts every staged jar and restarts the framework.  A plain reboot also
# restores everything (the mounts are non-persistent).

JARS="ReaderSDK ReaderSDK-impl Reader-utils Reader-plugin Reader-assets \
      ReaderContentSDK reader-commons MobiReader-impl PDFReader-impl \
      HTMLReader-impl TopazReader-impl YJReader-impl MobipocketCoreReader mobi8"

echo "== Reader 5.13.7 uninstall $(date) =="
for j in $JARS; do
    umount "/opt/amazon/ebook/lib/$j.jar" 2>/dev/null && echo "unmounted $j.jar"
done
echo "remaining: $(grep -c ' /opt/amazon/ebook/lib/' /proc/self/mountinfo)"

echo "== restarting framework =="
/sbin/stop framework >/dev/null 2>&1
sleep 5
/sbin/start framework >/dev/null 2>&1
sleep 35
echo "cvm=$(pidof cvm)"
echo "RESULT: restored stock 5.12 reader"
