#!/bin/sh
# diag_library_freeze.sh - run ON the Kindle (root, over SSH) WHILE KPP is hung.
# Read-only. Writes a report to /mnt/us/kpp/diag_freeze.txt and prints a verdict.
# Use:  sh /mnt/us/kpp/diag_library_freeze.sh            (after the freeze)
#       sh /mnt/us/kpp/diag_library_freeze.sh <pid>      (explicit pid)
PID=${1:-$(pidof KPPMainApp | awk '{print $1}')}
[ -n "$PID" ] || { echo "KPP not running"; exit 1; }
O=/mnt/us/kpp/diag_freeze.txt
exec >"$O" 2>&1
echo "== KPP DIAG $(date) pid=$PID"
tr '\0' ' ' < /proc/$PID/cmdline; echo
echo "== libs of interest (base-addr  path)"
awk '{split($1,a,"-"); if ($6 ~ /(liblipc|libdbus|KSDKLibrary|kindleipc|ReactNative|libhermes|KPPMainApp)/) print a[1], $6}' /proc/$PID/maps | sort -u
echo "== CPU ticks (idle vs spinning)"
A=$(awk '{print $14+$15}' /proc/$PID/stat); sleep 5
B=$(awk '{print $14+$15}' /proc/$PID/stat)
echo "ticks before=$A after=$B  (delta 0 => idle/blocked, delta>0 => spinning)"
echo "== threads  (tid state comm wchan syscall[first arg])"
for T in /proc/$PID/task/*; do
  t=${T##*/}; S=$(cat $T/stat 2>/dev/null); [ -n "$S" ] || continue
  C=$(echo "$S" | sed 's/^[0-9]* (\(.*\)) .*/\1/')
  ST=$(echo "$S" | awk '{print $3}')
  W=$(cat $T/wchan 2>/dev/null); SC=$(cat $T/syscall 2>/dev/null | awk '{print $1}')
  printf '%s %s %-18s wchan=%-14s sys=%s\n' "$t" "$ST" "$C" "${W:-?}" "${SC:-?}"
done
echo "== blocked threads: decode syscall args / poll fds"
for T in /proc/$PID/task/*; do
  t=${T##*/}; SC=$(cat $T/syscall 2>/dev/null) || continue
  set -- $SC
  case "$1" in
    168|336)   # poll / ppoll
      PTR=$2; N=$3; [ "$N" -gt 64 ] 2>/dev/null && N=64
      echo "-- tid $t poll(ptr=$PTR nfds=$N timeout=$4)"
      if [ "$N" -gt 0 ]; then
        dd if=/proc/$PID/mem bs=1 skip=$((PTR)) count=$((N*8)) 2>/dev/null \
          | od -A n -v -t u4 | tr -s ' ' '\n' | grep -v '^$' \
          | awk 'NR%2{f=$1;next}{print f, $1}' > /tmp/pf.$$
        while read fd ev; do
          tgt=$(readlink /proc/$PID/fd/$fd 2>/dev/null)
          ino=$(stat -L -c %i /proc/$PID/fd/$fd 2>/dev/null)
          un=$(grep " $ino " /proc/net/unix 2>/dev/null | head -1)
          echo "   fd=$fd -> ${tgt:-?} unix:[${un:-none}]"
        done < /tmp/pf.$$
        rm -f /tmp/pf.$$
      fi ;;
    142) echo "-- tid $t select(n=$2)" ;;
    252|346) echo "-- tid $t epoll_wait(fd=$2)" ; readlink /proc/$PID/fd/$2 ;;
    240) echo "-- tid $t futex(uaddr=$2 op=$3)" ;;
    145) echo "-- tid $t read/write fd=$2" ; readlink /proc/$PID/fd/$2 ;;
    [0-9]*) echo "-- tid $t sys=$1 args: $*" ;;
  esac
done
echo "== lipc health (each probe capped at ~4s; HANG => bus/service wedged)"
probe() {
  lipc-probe -v "$1" >/tmp/pr.$$ 2>&1 & p=$!; i=0
  while kill -0 $p 2>/dev/null && [ $i -lt 4 ]; do sleep 1; i=$((i+1)); done
  if kill -0 $p 2>/dev/null; then kill $p 2>/dev/null; echo "  $1  HANG(>4s)"; else
    echo "  $1  OK: $(head -3 /tmp/pr.$$ | tr '\n' '|')"; fi
}
for s in appmgrd household amazonRegistrationService stored \
         KSDKLibrary.Actions KSDKLibrary.Downloads ksdkMembership kppstorage; do
  probe com.lab126.$s
done
echo "  -- services matching ksdk/kpp/stored:"
lipc-probe -l 2>/dev/null | grep -iE 'ksdk|kppstorage|stored|readnow' | sed 's/^/    /'
echo "== /var/local inputs KSDK/KPP read"
for f in /var/local/cc.db /var/local/ksdk.library.settings.db /var/local/LIBRARY_CONFIG \
         /var/local/CHROME_CONFIG /var/local/IN_ASR_MODE /var/local/recent_searches.json \
         /var/local/token/activeprofile.txt /var/local/java/prefs/household.json \
         /var/local/kppmainapp_daemon_fm.txt; do ls -l "$f" 2>&1; done
echo "== locks / owners of the DB files"
for f in /var/local/cc.db /var/local/ksdk.library.settings.db; do
  ino=$(stat -c %i "$f" 2>/dev/null); echo "  $f inode=$ino"
  grep " $ino " /proc/locks 2>/dev/null | sed 's/^/    /'
done
for p in /proc/[0-9]*; do
  for fd in $p/fd/*; do
    L=$(readlink "$fd" 2>/dev/null); case "$L" in
      /var/local/cc.db|/var/local/ksdk.library.settings.db) echo "  ${p##*/} $L";;
    esac
  done
done
echo "== KPP stdout log tail"
tail -25 /mnt/us/kpp/run.log 2>/dev/null | sed 's/^/  /'
echo "== kppTopChrome windows (0 => init aborted before window creation)"
DISPLAY=:0 xwininfo -root -tree 2>/dev/null | grep -c kppTopChrome
echo "== daemon"; pidof KPPMainAppDaemon 2>/dev/null || echo "  KPPMainAppDaemon NOT running"
echo "== END -> $O"
echo "VERDICT: poll on system_bus_socket + futex sleepers => lipc/dbus stall (H1)."
echo "         poll on X11 socket, ticks delta 0, no deadlock => chain dropped (H2)."
echo "         /proc/locks names another pid => cc.db lock (H3)."
