#!/bin/bash
# Moving a process's memory to sysmem with system RAM in pieces does not hold
# the RM locks while the kernel reclaims and compacts RAM (problem #18). On
# the host (Path of Exile 2, 2026-12-12..15, zram swap 15-38 GB in use) each
# such move allocated its system pages (2 MB, 64 KB) with NVIDIA's
# __GFP_RETRY_MAYFAIL, under the RM API and GPU locks: 0.2-0.8 s per move
# while the game and kwin waited. Now the move takes what NVIDIA's page pool
# and the free lists hold, fails fast otherwise, and the pool is filled
# outside the locks for the next try.
# Setup: app A (compr-test: a 1 GB image of a dedicated allocation, which gets
# 2 MB pages as the host's were, every pixel different, checked against what
# it wrote every 2 s), hidden by the hints; NVIDIA's page pool
# emptied before each part (drop_caches runs the shrinkers). The time a move
# spends allocating system pages (vidmem_move's sysalloc_us, a trace instance
# of its own) is measured:
#   0. RAM whole: A moved out (the reference), then back.
#   1. RAM in pieces the kernel cannot compact (ramfrag --lock: every second
#      4 KB page kept and locked, compact_unevictable_allowed 0, little left
#      whole): A moved out by hand, three times, 2 s apart.
#   2. RAM in pieces it can compact (ramfrag without --lock): A moved out by
#      hand every 2 s until it is in sysmem.
#   3. RAM nearly full of data a swap on zram cannot squeeze much (ramfrag
#      --whole; a 6 GB zram swap made for the test if there is no swap), as on
#      the host: a 2 MB page then needs pages swapped out first. A moved out
#      every 2 s until it is in sysmem.
# Checks: in 1, 2 and 3 no move spends more than twice the reference plus
# 50 ms allocating (before: the kernel reclaimed, swapped out and compacted
# inside the call); in 2 and 3 A is in sysmem within 20 s; A's image stays right; the kernel log
# stays clean. Run as root or with sudo -n, nobody logged in (the hints are
# written by hand). Ends with SYSALLOCTEST PASS|FAIL.
#   ./sysalloc-test.sh [SIZE=16384 (pixels a side: 1 GB)]
cd "$(dirname "$0")" || exit 1
size=${1:-16384}
amb=$(( size * size * 4 >> 20 ))
H=/proc/driver/nvidia/vidmem_hints
T=$(mktemp -d /tmp/sysalloc-test.XXXX)
T0=$(date '+%F %T')
fails=0
fail() { echo "  FAIL: $*"; fails=$((fails + 1)); }
st() { sudo -n ../evict.sh status; }
col() { st | awk -v p="$1" -v c="$2" '$1 == p {print $c; exit}'; }
klog() { sudo journalctl -k --since "$T0" --no-pager; }
wait_ok() { local i n=$(grep -c '^OK' "$1"); for i in $(seq 600); do (( $(grep -c '^OK' "$1") > n )) && return 0; grep -q 'MISMATCH\|rror' "$1" && return 1; sleep 0.2; done; return 1; }
wait_frag() { local i; for i in $(seq 300); do grep -q '^RAMFRAG\|^FATAL' "$1" && return; sleep 0.2; done; }
cua=/proc/sys/vm/compact_unevictable_allowed
mmc=/proc/sys/vm/max_map_count     # every locked page of ramfrag is a mapping of its own
oldcua=$(cat $cua) oldmmc=$(cat $mmc)
TI=/sys/kernel/tracing/instances/sysalloc-test
a= frag= zram=
cleanup() {
    [[ -n $frag ]] && sudo -n pkill -TERM -x ramfrag 2>/dev/null
    kill $a 2>/dev/null; wait 2>/dev/null
    echo "$oldcua" | sudo -n tee $cua >/dev/null
    echo "$oldmmc" | sudo -n tee $mmc >/dev/null
    sudo -n rmdir $TI 2>/dev/null
    [[ -n $zram ]] && { sudo -n swapoff "$zram"; sudo -n zramctl --reset "$zram"; } 2>/dev/null
    echo >"$H" 2>/dev/null; rm -rf "$T"
}
trap cleanup EXIT
sudo -n mkdir -p $TI && echo 1 | sudo -n tee $TI/events/nvidia_vidmem/vidmem_move/enable >/dev/null ||
    { echo "  FAIL: no trace instance"; echo "SYSALLOCTEST FAIL 1"; exit 0; }
pool_empty() { sync; echo 3 | sudo -n tee /proc/sys/vm/drop_caches >/dev/null; }
# One move by hand: "<ms allocating system pages> <ms in all> <MB moved> <failed>".
move_out() {
    echo | sudo -n tee $TI/trace >/dev/null
    sudo -n ../evict.sh evict "$a" >"$T/ev.log" 2>&1
    sudo -n cat $TI/trace | grep -o 'op=evict .*' | awk '
        { for (i = 1; i <= NF; i++) { split($i, kv, "="); v[kv[1]] = kv[2] }
          sa += v["sysalloc_us"]; tot += v["total_us"]; mb += v["kb"] / 1024; nf += v["failed"] }
        END { printf "%d %d %d %d\n", sa / 1000, tot / 1000, mb, nf }'
}
frag_start() {     # $1: --lock, --whole or nothing
    sudo -n ./ramfrag --leave-mb 128 $1 >"$T/frag.log" 2>&1 &
    frag=$!
    wait_frag "$T/frag.log"
    grep -q '^RAMFRAG' "$T/frag.log" || { fail "ramfrag: $(tail -1 "$T/frag.log")"; return 1; }
    echo "  $(head -1 "$T/frag.log"); $(grep MemFree /proc/meminfo | tr -s ' ')"
}
# ramfrag itself: sudo does not pass on a signal from its own process group.
frag_stop() { sudo -n pkill -TERM -x ramfrag 2>/dev/null; wait "$frag" 2>/dev/null; frag=; sleep 1; }
back() { sudo -n ../evict.sh restore "$a" >/dev/null 2>&1; }

( printf '%s h\n' "$BASHPID" >"$H"
  exec ./compr-test --size "$size" --mode hold --noise --interval-ms 2000 --iterations 1000000 ) >"$T/a.log" 2>&1 &
a=$!
wait_ok "$T/a.log" || { echo "  FAIL: A did not start: $(tail -1 "$T/a.log")"; echo "SYSALLOCTEST FAIL 1"; exit 0; }
echo "  A: $(head -1 "$T/a.log")"

echo "  0. RAM whole"
pool_empty
read -r sa0 tot0 mb0 nf0 <<<"$(move_out)"
echo "    move: ${sa0:-?} ms allocating, ${tot0:-?} ms in all, ${mb0:-?} MB moved, ${nf0:-?} failed"
[[ ${mb0:-0} -ge $((amb * 9 / 10)) ]] || fail "the reference move moved only ${mb0:-?} MB"
limit=$(( 2 * ${sa0:-0} + 50 ))
back

echo "  1. RAM in pieces that cannot be compacted (allocating: at most $limit ms a move)"
echo 0 | sudo -n tee $cua >/dev/null
echo 4000000 | sudo -n tee $mmc >/dev/null
pool_empty
if frag_start --lock; then
    for i in 1 2 3; do
        read -r sa tot mb nf <<<"$(move_out)"
        echo "    move $i: ${sa:-?} ms allocating, ${tot:-?} ms in all, ${mb:-?} MB moved, ${nf:-?} failed"
        (( ${sa:-0} <= limit )) || fail "move $i spent $sa ms allocating system pages under the locks"
        sleep 2
    done
    frag_stop
fi
echo "$oldcua" | sudo -n tee $cua >/dev/null
back

echo "  2. RAM in pieces the kernel can compact"
pool_empty
in=
if frag_start; then
    for i in $(seq 10); do
        read -r sa tot mb nf <<<"$(move_out)"
        ram=$(col "$a" 4)
        echo "    move $i: ${sa:-?} ms allocating, ${tot:-?} ms in all, ${mb:-?} MB moved, ${nf:-?} failed; A has ${ram:-?} MB in sysmem"
        (( ${sa:-0} <= limit )) || fail "move $i spent $sa ms allocating system pages under the locks"
        (( ${ram:-0} >= amb * 9 / 10 )) && { in=$((i * 2)); break; }
        sleep 2
    done
    [[ -n $in ]] && echo "  A in sysmem after about $in s" || fail "A not in sysmem after 20 s (${ram:-?} MB there)"
    frag_stop
fi
back

echo "  3. RAM nearly full, swap on zram"
if [[ -z $(swapon --noheadings) ]]; then
    sudo -n modprobe zram 2>/dev/null
    for i in $(seq 25); do      # the device node comes a moment after the module
        zram=$(sudo -n zramctl --find --size 6G --algorithm zstd 2>/dev/null) && [[ -n $zram ]] && break
        sleep 0.2
    done
    [[ -n $zram ]] && sudo -n mkswap "$zram" >/dev/null && sudo -n swapon -p 100 "$zram" || { fail "no zram swap"; zram=; }
fi
pool_empty
in=
if [[ -n $(swapon --noheadings) ]] && frag_start --whole; then
    for i in $(seq 10); do
        read -r sa tot mb nf <<<"$(move_out)"
        ram=$(col "$a" 4)
        echo "    move $i: ${sa:-?} ms allocating, ${tot:-?} ms in all, ${mb:-?} MB moved, ${nf:-?} failed; A has ${ram:-?} MB in sysmem; swap used $(free -m | awk '/^Swap/ {print $3}') MB"
        (( ${sa:-0} <= limit )) || fail "move $i spent $sa ms allocating system pages under the locks"
        (( ${ram:-0} >= amb * 9 / 10 )) && { in=$((i * 2)); break; }
        sleep 2
    done
    [[ -n $in ]] && echo "  A in sysmem after about $in s" || fail "A not in sysmem after 20 s (${ram:-?} MB there)"
    frag_stop
fi
klog | grep -E 'pool being filled' | tail -2 | sed 's/^/  /'

# Two more checks of the whole image, from wherever it is now.
wait_ok "$T/a.log" && wait_ok "$T/a.log" || fail "A: $(grep -m1 -E 'MISMATCH|rror' "$T/a.log" || tail -1 "$T/a.log")"
kill $a 2>/dev/null; wait $a 2>/dev/null; a=
grep -q MISMATCH "$T/a.log" && fail "A's image changed: $(grep -m1 MISMATCH "$T/a.log")"
echo "  A: $(grep -c '^OK' "$T/a.log") checks of the image, $(grep -c MISMATCH "$T/a.log") mismatches"
klog | grep -E 'Xid|BUG:|Oops|general protection|[Aa]ssert|blocked for more' | tail -5
klog | grep -qE 'Xid|BUG:|Oops|general protection|Assertion failed|blocked for more' && fail "kernel log"
(( fails == 0 )) && echo "SYSALLOCTEST PASS" || echo "SYSALLOCTEST FAIL $fails"
