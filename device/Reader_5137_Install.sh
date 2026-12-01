#!/bin/sh
# Name: Reader 5.13.7 jars — install (bind mount, non-persistent)
#
# Brings the 5.13.7 reader stack (which emits the KPP/5.16-style chrome config
# via `configureChrome`) onto 5.12.2.2 so KPPMainAppV2 can draw the new reader
# top bar.  Everything is bind-mounted from /mnt/us, so a reboot restores the
# stock 5.12 reader.
#
# Jar set = L14 S1 + S2 (14 jars).  The 5.13.7-only EInkFastMetricService
# classes are pre-merged into the staged ReaderSDK-impl.jar (5.12's
# /opt/amazon/ebook/lib is read-only and has no such file to mount over).
#
# After this script finishes, run ReactUI_V2_16.sh to bring V2 back.

K=/mnt/us/kpp
L=$K/lib5137
JARS="ReaderSDK ReaderSDK-impl Reader-utils Reader-plugin Reader-assets \
      ReaderContentSDK reader-commons MobiReader-impl PDFReader-impl \
      HTMLReader-impl TopazReader-impl YJReader-impl MobipocketCoreReader mobi8"

echo "== Reader 5.13.7 install $(date) =="
for j in $JARS; do
    [ -f "$L/$j.jar" ] || { echo "ERROR: missing $L/$j.jar"; exit 1; }
done

for j in $JARS; do
    mount --bind "$L/$j.jar" "/opt/amazon/ebook/lib/$j.jar" 2>/dev/null \
        && echo "mounted $j.jar" || echo "WARN: mount failed $j.jar (already mounted?)"
done
echo "active overrides: $(grep -c ' /opt/amazon/ebook/lib/' /proc/self/mountinfo)"

echo "== restarting framework (screen goes blank ~40s) =="
/sbin/stop framework >/dev/null 2>&1
sleep 5
/sbin/start framework >/dev/null 2>&1
sleep 35

echo "cvm=$(pidof cvm)"
echo "activeApp=$(lipc-get-prop com.lab126.appmgrd activeApp 2>&1)"
echo "RESULT: installed (reader chrome test ready)"
