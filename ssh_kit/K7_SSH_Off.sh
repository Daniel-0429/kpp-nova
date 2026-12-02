#!/bin/sh
# Name: K7 SSH Off
# Author: Daniel
#
# Stops the dropbear server started by "K7 SSH On".

K=/mnt/us/ssh_kit
printf '== K7 SSH Off ==\n%s\n' "$(date)" >> "$K/status.txt" 2>/dev/null
for p in $(pidof dropbear 2>/dev/null); do
  kill "$p" 2>/dev/null
done
rm -f "$K/dropbear.pid"
echo "stopped: pid=$(pidof dropbear 2>/dev/null)" >> "$K/status.txt" 2>/dev/null
