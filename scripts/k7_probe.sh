#!/bin/sh
# Name: K7 Probe
# Author: Daniel
#
# WinterBreak2 scriptlet: copy to /mnt/us/documents/, tap once in the Library.
# It writes /mnt/us/k7_probe/report.txt (plus raw logs). Nothing is modified.
# Tested shell: busybox ash, no bashisms.

OUT=/mnt/us/k7_probe
R="$OUT/report.txt"
mkdir -p "$OUT" 2>/dev/null
: > "$R" 2>/dev/null || exit 1

log() { echo "$@" >> "$R"; }
sec() { echo "" >> "$R"; echo "########## $* ##########" >> "$R"; }
run() { echo "" >> "$R"; echo "\$ $*" >> "$R"; "$@" >> "$R" 2>&1; }

sec "META"
log "date      : $(date 2>&1)"
log "uptime    : $(cat /proc/uptime 2>&1)"
log "script    : $0"
log "cwd       : $(pwd 2>&1)"
log "id        : $(id 2>&1)"

sec "MODEL / FIRMWARE"
log "prettyversion: $(cat /etc/prettyversion.txt 2>&1)"
log "version.txt  : $(cat /etc/version.txt 2>&1)"
log "board        : $(cat /proc/device-tree/model 2>/dev/null | tr -d '\000')"
log "serial(usid) : $(cat /proc/usid 2>&1)"
log "serial(sys)  : $(grep -i serial /proc/cpuinfo 2>/dev/null | head -3)"
run uname -a
run cat /proc/cpuinfo
run free

sec "MOUNTS"
run cat /proc/mounts
run df -h
run df -k /
log "mntroot  : $(command -v mntroot 2>&1)"
log "root rw? : $(grep -E ' / (rootfs|ext[34]|squashfs)' /proc/mounts 2>&1)"

sec "PARTITIONS"
run cat /proc/partitions
run cat /proc/mtd
if command -v fdisk >/dev/null 2>&1; then
  run fdisk -l /dev/mmcblk0
fi
run ls -l /dev/mmcblk0 /dev/mmcblk0p1 /dev/mmcblk0p2 2>&1

sec "UI STACK PRESENT?"
for p in /app /app/bin /app/bin/KPPMainApp /app/bin/KPPMainAppV2 \
         /app/lib/libKSDKLibrary.so /app/KPPMainApp/js/KPPMainApp.js.hbc \
         /usr/local/arxiv /usr/local/luajit /usr/bin/mesquite /usr/bin/pillow \
         /opt/amazon/ebook/booklet /etc/upstart/kppmainapp.conf \
         /etc/upstart/kaf.conf /usr/share/webkit-1.0 /usr/share/fonts; do
  if [ -e "$p" ]; then
    log "yes  $p"
  else
    log "no   $p"
  fi
done

sec "ROOTFS LAYOUT (top level)"
run ls -la /
sec "UI DIRS"
run ls -la /app 2>&1
run ls -la /usr/local 2>&1
run ls -la /opt/amazon/ebook 2>&1
run ls -la /opt/amazon/ebook/booklet 2>&1
run ls -la /etc/upstart 2>&1

sec "GLIBC / DYNAMIC LINKER (KEY ABI FACT)"
run ls -l /lib/libc.so.6 /lib/ld-linux.so.3 /lib/ld-2.20.so 2>&1
log "--- max GLIBC symbols in /lib/libc.so.6 ---"
if command -v strings >/dev/null 2>&1; then
  strings /lib/libc.so.6 2>/dev/null | grep -o 'GLIBC_2\.[0-9]*' | sort -u | tail -8 >> "$R"
  log "--- libstdc++ / libgcc ---"
  ls -l /usr/lib/libstdc++* /lib/libgcc_s* 2>&1 >> "$R"
else
  log "strings not available"
fi
run /lib/ld-linux.so.3 --version

sec "RUNNING UI PROCESSES"
run pidof Xorg
run pidof cvm
run pidof framework
run pidof pillow
run pidof KPPMainApp
run ps
run lipc-probe -l

sec "KPM / JAILBREAK STATE"
run ls -la /var/local/kmc /var/local/kmc/bin 2>&1
run ls -la /libkh /libkh/bin 2>&1
run ls -la /etc/uks 2>&1
run ls -l /etc/uks.sqsh 2>&1
for f in /PRE_GM_DEBUGGING_FEATURES_ENABLED__REMOVE_AT_GMC /MNTUS_EXEC /var/local/jailbreak.txt; do
  log "$(ls -l $f 2>&1)"
done

sec "APPREG (handler list)"
run ls -l /var/local/appreg.db
if command -v sqlite3 >/dev/null 2>&1; then
  run sqlite3 -readonly /var/local/appreg.db "select handlerId from handlerIds order by 1;"
  run sqlite3 -readonly /var/local/appreg.db "select handlerId,interface,contentId,defaultAssoc from associations limit 60;"
  run sqlite3 -readonly /var/local/appreg.db "select handlerId,name,value from properties where name like '%command%' limit 40;"
else
  log "sqlite3 not available"
fi

sec "DOCUMENTS / FREE SPACE"
run ls -la /mnt/us
run ls -la /mnt/us/documents
run df -h /mnt/us

sec "DONE"
log "report: $R"
sync
