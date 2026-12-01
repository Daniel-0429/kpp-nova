#!/bin/sh
# lipcspy_report.sh - summarize the log written by tools/lipcspy.so
#
# Run ON the Kindle right after KPP has frozen:
#   sh /mnt/us/kpp/lipcspy_report.sh [logfile]
#
# Prints, in order:
#   1. totals (entered / returned, per-thread call counts)
#   2. the last 20 log lines verbatim
#   3. UNRETURNED: calls whose '>' line has no matching '<' line.  The newest
#      one is the call the thread is still inside -> that is the hang.
#   4. SLOWEST: the slowest calls that did return (a 10 s / 20 s entry here is
#      liblipc's PrvGetPropAccessTimeout expiring).
#
# Matching is per-thread, last-in-first-out: every '>' pushes (function, args,
# timestamp) on that tid's stack and every '<' pops the newest entry with the
# same function name.  Lines starting with '#' (the banner) are ignored.

LOG=${1:-/mnt/us/kpp/lipcspy.log}

if [ ! -f "$LOG" ]; then
    echo "lipcspy_report: no log at $LOG"
    echo "  (was the process started with lipcspy.so in LD_PRELOAD, and is"
    echo "   /mnt/us writable?)"
    exit 1
fi

PID=$(pidof KPPMainApp 2>/dev/null | awk '{print $1}')

ENT=$(grep -c ' > tid=' "$LOG" 2>/dev/null)
RET=$(grep -c ' < tid=' "$LOG" 2>/dev/null)
[ -n "$ENT" ] || ENT=0
[ -n "$RET" ] || RET=0

echo "== lipcspy report  $(date)"
echo "== log=$LOG"
echo "== lines=$(wc -l < "$LOG") bytes=$(wc -c < "$LOG")"
echo "== calls: entered=$ENT returned=$RET${PID:+  (KPP pid=$PID)}"
echo "== calls per thread:"
awk '$2 == ">" { t = $3; sub(/^tid=/, "", t); n[t]++ }
     END { for (t in n) printf "   tid %s: %d calls\n", t, n[t] }' "$LOG" |
    sort -k2 -n | sed 's/^/ /'

echo
echo "== last 20 lines"
tail -20 "$LOG" | sed 's/^/  /'

echo
# uptime in whole seconds -> microseconds (shell arithmetic is 64-bit; awk %d
# would truncate on 32-bit busybox).  Used to age a log whose process stopped
# logging at the freeze.
UP=$(cut -d. -f1 /proc/uptime 2>/dev/null)
NOW=$(( ${UP:-0} * 1000000 ))
echo "== unreturned calls (hold time counted to the newest log line / now)"
UNR=$(awk -v NOW="$NOW" '
    BEGIN { SUBSEP = "\034"; maxts = 0 }
    # ">" push: remember function, full call text and entry timestamp
    $2 == ">" {
        ts = $1 + 0
        tid = $3; sub(/^tid=/, "", tid)
        fn = $4; sub(/\(.*/, "", fn)
        call = $4; for (i = 5; i <= NF; i++) call = call " " $i
        if (ts > maxts) maxts = ts
        d[tid]++
        k = tid SUBSEP d[tid]
        F[k] = fn; A[k] = call; T[k] = ts
        entered++
        next
    }
    # "<" pop the newest entry of this tid with the same function
    $2 == "<" {
        ts = $1 + 0
        tid = $3; sub(/^tid=/, "", tid)
        fn = $4
        if (ts > maxts) maxts = ts
        j = 0
        for (i = d[tid]; i >= 1; i--)
            if (F[tid SUBSEP i] == fn) { j = i; break }
        if (j == 0) { orphan++; next }
        k = tid SUBSEP j
        F[k] = "\001done\001"; delete T[k]
        while (d[tid] > 0 && F[tid SUBSEP d[tid]] == "\001done\001") {
            delete F[tid SUBSEP d[tid]]; delete A[tid SUBSEP d[tid]]
            delete T[tid SUBSEP d[tid]]; d[tid]--
        }
        returned++
        next
    }
    END {
        n = 0
        # /proc/uptime advances the clock to "now"; ignore it if it is on a
        # different base (containers) or more than 2h ahead (stale log).
        if (NOW > maxts && NOW - maxts < 7200 * 1000000) maxts = NOW
        for (k in T) {
            split(k, p, SUBSEP)
            held = (maxts - T[k]) / 1000000
            printf "%.3f\t%s\t%s\n", held, p[1], A[k]
            n++
        }
        if (!n) print "0\t-\t(none)"
        if (orphan) printf "0\t-\t(%d exit line(s) without a matching entry)\n", orphan
    }
' "$LOG" | sort -rn)

echo "$UNR" | while IFS='	' read -r held tid call; do
    [ "$call" = "(none)" ] && { echo "  UNRETURNED: none - every logged lipc call returned."; continue; }
    case "$call" in
        "("*) echo "  note: $call"; continue ;;
    esac
    comm=""
    [ -n "$PID" ] && [ -r "/proc/$PID/task/$tid/comm" ] && comm=$(cat "/proc/$PID/task/$tid/comm" 2>/dev/null)
    echo "  UNRETURNED: $call held by tid $tid${comm:+ ($comm)} for $(printf '%.1f' "$held")s"
done

echo
echo "== slowest returned calls (dt>=100ms)"
awk '
    $2 == "<" {
        dt = 0
        for (i = 5; i <= NF; i++)
            if ($i ~ /^dt=/) { dt = $i; sub(/^dt=/, "", dt); sub(/us$/, "", dt); dt = dt + 0 }
        tid = $3; sub(/^tid=/, "", tid)
        if (dt >= 100000)
            printf "%8.3fs  tid=%-6s %s %s %s\n", dt / 1000000, tid, $4, $5, $6
    }
' "$LOG" | sort -rn | head -15 | sed 's/^/  /'

echo
echo "== how to read this"
echo "  * UNRETURNED names the exact liblipc call the thread is stuck in."
echo "    tid -> /proc/<pid>/task/<tid>/comm tells you JSQueue / NativeQueue / ..."
echo "  * A '>' with no dbus_ '>' underneath it => blocked on liblipc's global"
echo "    dbus mutex, not on the bus (another tid holds it: look for its own"
echo "    unreturned call)."
echo "  * send_with_reply_and_block with timeout_ms=-1 or 25000 + no '<' =>"
echo "    libdbus round-trip that never answered (H1a/H1b)."
echo "  * Nothing unreturned at all => the JS thread is NOT inside liblipc;"
echo "    look at SQLite/ICU/X11 (H2) or a dropped JS chain (H3)."
