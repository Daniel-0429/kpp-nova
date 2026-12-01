#!/bin/sh
# Name: SSH On (tap to start)
# Starts the dropbear SSH server so the computer can connect.
# Connection from computer:
#   ssh -i kindle_k7_ed25519 root@<device-ip>
# Status shown on screen at the end.

/mnt/us/ssh_kit/K7_SSH_On.sh >/dev/null 2>&1

sleep 1
IP=$(ifconfig wlan0 2>/dev/null | grep -a "inet addr" | sed -n "s/.*addr:\([0-9.]*\).*/\1/p")
if pidof dropbear >/dev/null 2>&1; then
    eips -f 1 "SSH: ON  IP: ${IP:-no-wifi}"
    eips -f 2 "Connect: ssh -i kindle_k7_ed25519 root@${IP:-?}"
else
    eips -f 1 "SSH: FAILED - check /mnt/us/ssh_kit/status.txt"
fi
