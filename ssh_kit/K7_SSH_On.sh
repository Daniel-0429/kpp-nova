#!/bin/sh
# Name: K7 SSH On
# Author: Daniel
#
# Starts a static dropbear SSH server on port 22 (Wi-Fi).
# Key-only auth. Public key: /mnt/us/.ssh/authorized_keys
# Status/log: /mnt/us/ssh_kit/status.txt

K=/mnt/us/ssh_kit
LOG=$K/status.txt
AUTH=/var/ssh
mkdir -p "$K" "$AUTH" 2>/dev/null
: > "$LOG" 2>/dev/null
exec >> "$LOG" 2>&1

echo "== K7 SSH On =="
echo "date: $(date)"
echo "uname: $(uname -a)"
echo "id: $(id)"

# ---- payload present? ----
for f in dropbear dropbearkey authorized_keys; do
  if [ -f "$K/$f" ]; then echo "ok   $K/$f"; else echo "MISS $K/$f"; fi
done
if [ ! -f "$K/dropbear" ] || [ ! -f "$K/dropbearkey" ]; then
  echo "RESULT: FAIL (payload missing)"
  exit 1
fi

chmod +x "$K/dropbear" "$K/dropbearkey" 2>/dev/null

# ---- can we execute from /mnt/us? if not, stage in /tmp ----
BIN=$K/dropbear
KEYGEN=$K/dropbearkey
"$BIN" -h >/dev/null 2>&1
rc=$?
if [ $rc -eq 126 ] || [ $rc -eq 127 ]; then
  echo "note: /mnt/us not executable, staging to /tmp"
  cp "$K/dropbear" "$K/dropbearkey" /tmp/ 2>/dev/null
  chmod +x /tmp/dropbear /tmp/dropbearkey 2>/dev/null
  BIN=/tmp/dropbear
  KEYGEN=/tmp/dropbearkey
fi
echo "dropbear self-test rc=$rc"

# ---- authorized keys ----
# NOTE: /mnt/us is vfat/fuse (0777), dropbear rejects group/other-writable keys.
# /var/local is ext3 and survives reboot.
cp "$K/authorized_keys" "$AUTH/authorized_keys" 2>/dev/null
chmod 700 "$AUTH" 2>/dev/null
chmod 600 "$AUTH/authorized_keys" 2>/dev/null
echo "authorized_keys: $(wc -l < "$AUTH/authorized_keys" 2>/dev/null) line(s) at $AUTH"
ls -ld "$AUTH" "$AUTH/authorized_keys" 2>&1

# ---- host key ----
if [ ! -f "$K/host_ed25519" ]; then
  echo "generating host key..."
  "$KEYGEN" -t ed25519 -f "$K/host_ed25519" >> "$LOG" 2>&1
fi
if [ ! -f "$K/host_ed25519" ]; then
  echo "RESULT: FAIL (host key)"
  exit 1
fi

# ---- restart server ----
for p in $(pidof dropbear 2>/dev/null); do
  kill "$p" 2>/dev/null
done
sleep 1
"$BIN" -r "$K/host_ed25519" -D "$AUTH" -s -p 22 -P "$K/dropbear.pid" >> "$K/dropbear.log" 2>&1 &
sleep 2

# ---- firewall ----
iptables -I INPUT -i wlan0 -p tcp --dport 22 -j ACCEPT 2>>"$LOG"
iptables -I INPUT -i usb0  -p tcp --dport 22 -j ACCEPT 2>>"$LOG"

# ---- report ----
echo "pid: $(cat "$K/dropbear.pid" 2>/dev/null) / $(pidof dropbear 2>/dev/null)"
echo "--- wlan0 ---"
ifconfig wlan0 2>&1 | grep -E 'inet addr|HWaddr'
echo "--- listening ---"
if grep -q ':0016 ' /proc/net/tcp 2>/dev/null; then
  echo "tcp :22 LISTEN"
else
  echo "no :22 listener in /proc/net/tcp"
fi
echo "--- last dropbear log ---"
tail -5 "$K/dropbear.log" 2>/dev/null
echo "RESULT: DONE"
