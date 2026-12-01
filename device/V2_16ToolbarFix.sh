#!/bin/sh
# Name: V2_16ToolbarFix
# Hides the 5.12 legacy Java toolbar windows while the 5.16 V2 runs.
# The V2 binary paints its own app toolbars; the legacy ones (titleBar +
# searchBar from CVM) overlap it on app switch.  Non-persistent: they come
# back on framework restart; just re-run this script (or tap it from
# documents when the old bars reappear).

for w in $(DISPLAY=:0 xwininfo -root -tree 2>/dev/null |
           grep -E 'titleBar_ID:system|searchBar_ID:system' |
           awk '{print $1}'); do
    DISPLAY=:0 /mnt/us/kpp/xunmap "$w" >/dev/null 2>&1
done
echo "legacy toolbar hidden"
