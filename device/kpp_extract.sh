#!/bin/sh
# Name: KindleReactUI Extract — pull the Amazon binaries our runtime needs
#
# This project does NOT ship any Amazon firmware content.  Instead this script
# copies the handful of files ReactUI needs **from the device itself**, right
# after the user has installed the 5.16.2.1.1 update on their own Kindle.
# The extracted files stay on the user's device (or their own SD backup) and
# are never redistributed with the source.
#
# What gets extracted (from the device's own /app and /usr trees):
#   app16/                      the 5.16 KPP application tree (/app)
#     bin/KPPMainAppV2          the KPP home/library/settings app
#     bin/JunoStatusBarDriver   the 5.16 status bar
#     KPPMainApp/js/*.hbc       the React bundles
#     KPPMainApp/res/           icons & resources (incl. KPPUIChrome)
#     lib/*.so                  the 5.16 shared libraries
#   appmgr516/                  the 5.16 appmgrd + libappmgr (window manager)
#
# Usage (on the Kindle, over SSH or a script launcher):
#   sh kpp_extract.sh              # extract to /mnt/us/kpp/src/
#   sh kpp_extract.sh /mnt/us/backup   # extract somewhere else
#
# Everything lands under <dest>/ so it can be re-imported after a reboot,
# matching the layout ReactUI_V2_16.sh expects (/mnt/us/kpp/{app16,appmgr516}).

set -e
DEST=${1:-/mnt/us/kpp}
mkdir -p "$DEST/app16" "$DEST/appmgr516"

echo "== extracting 5.16 KPP runtime files from this device =="

# 1. the whole /app application tree (KPP UI + libs + resources)
#    ReactUI_V2_16.sh bind-mounts /mnt/us/kpp/app16 directly over /app, so the
#    tree is copied flat (no extra "app" level).
cp -r /app/. "$DEST/app16/"

# 2. the 5.16 window manager binaries (bind-mounted by ReactUI_V2_16.sh)
cp -p /usr/bin/appmgrd "$DEST/appmgr516/appmgrd"
cp -p /usr/lib/libappmgr.so.1.0 "$DEST/appmgr516/libappmgr.so.1.0"

echo "== done =="
echo "Extracted to $DEST:"
ls -R "$DEST" | head -30
cat <<NOTE

Legal note: these files are Amazon copyrighted software extracted from YOUR
OWN device, for YOUR OWN use, matching the firmware version installed on it.
Do not redistribute them; point other users at this script instead.
NOTE
