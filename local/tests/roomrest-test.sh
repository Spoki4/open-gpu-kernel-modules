#!/bin/bash
# A fruitless try to make room for one app does not turn away the window in
# focus (problem #19). On the host (2026-12-15 13:07-13:09) Chrome in focus
# remade 130 MB scanout buffers next to a game; after any app's make-room
# that found nothing, everybody's was skipped for a second ("nothing could be
# moved a moment ago"): 245 of Chrome's buffers refused untried, parts of the
# page blank. Now the rest holds back only the app whose try found nothing.
# Setup: twelve idle apps fill the card in 16 MB buffers, interleaved, every
# other one exits: free memory in pieces of 16 MB; the survivors are visible (the hints,
# written here); a process nobody may move takes all but 800 MB of the rest.
# App X (gbm-hog named tradingview), visible, asks for a 768 MB scanout
# buffer: no run holds it, and nobody may be moved for a visible app's window
# (the others are visible too): its try finds nothing. 0.3 s
# later app Y (gbm-hog named chrome), in focus, asks for two 256 MB scanout
# buffers: a window has to be cleared for them (the focus may move visible
# apps' memory).
# Checks: X got nothing; Y got both buffers and was not turned away for X's
# try; the survivors' content stays right; the kernel log stays clean. Run with
# nobody logged in (the hints are written by hand). Ends with
# ROOMRESTTEST PASS|FAIL.
#   ./roomrest-test.sh
cd "$(dirname "$0")" || exit 1
H=/proc/driver/nvidia/vidmem_hints
T=$(mktemp -d /tmp/roomrest-test.XXXX)
T0=$(date '+%F %T')
fails=0
fail() { echo "  FAIL: $*"; fails=$((fails + 1)); }
frag() { sudo -n ../evict.sh status | grep '^fragmentation' | sed 's/^fragmentation: //'; }
klog() { sudo journalctl -k --since "$T0" --no-pager; }
pids=()
pin=
trap 'kill "${pids[@]}" $pin $x $y 2>/dev/null; wait 2>/dev/null; : >"$H"; rm -rf "$T"' EXIT
names=(nvt-idle-a nvt-idle-b nvt-bg-a nvt-bg-b nvt-bg-c nvt-bg-d)
# All of the card but 256 MB, so that no long free run is left at the end.
free0=$(frag | grep -o 'free [0-9]*' | cut -d' ' -f2)
napps=12 amb=$(( (${free0:-11700} - 256) / 12 / 16 * 16 ))
for i in $(seq 0 $((napps - 1))); do
    ./"${names[i % 6]}" --mb "$amb" --chunk-mb 16 --idle --verify-s 2 --floor-mb 0 >"$T/p$i.log" 2>&1 &
    pids+=($!)
done
for i in $(seq 0 $((napps - 1))); do
    for _ in $(seq 150); do grep -q '^START' "$T/p$i.log" && break; sleep 0.2; done
done
keep=()
for i in $(seq 0 $((napps - 1))); do
    if (( i % 2 )); then kill "${pids[i]}"; wait "${pids[i]}" 2>/dev/null; else keep+=("${pids[i]}"); fi
done
sleep 1
# A process nobody may move (named like the login screen) takes all but
# 800 MB of what is free: X's 768 MB fit in it by size, and no window can be
# cleared for them (there is nowhere else to move what is in it).
ln -sf nvt-game ./sddm-greeter
free=$(frag | grep -o 'free [0-9]*' | cut -d' ' -f2)
./sddm-greeter --mb $(( ${free:-1000} - 800 )) --chunk-mb 16 --idle --floor-mb 0 >"$T/pin.log" 2>&1 &
pin=$!
for _ in $(seq 150); do grep -q '^START\|^FATAL' "$T/pin.log" && break; sleep 0.2; done
echo "holes:    $(frag)"
free=$(frag | grep -o 'free [0-9]*' | cut -d' ' -f2)

# X and Y wait for their go file, so that their pids are in the hints first.
cp ./gbm-hog "$T/tradingview"; cp ./gbm-hog "$T/chrome"
( while [[ ! -e $T/go-x ]]; do sleep 0.02; done
  exec "$T/tradingview" --force --scanout --size 12288x16384 --max 1 --floor-mb 0 --hold 8 ) >"$T/x.log" 2>&1 &
x=$!
( while [[ ! -e $T/go-y ]]; do sleep 0.02; done
  exec "$T/chrome" --force --scanout --size 8192x8192 --max 2 --floor-mb 0 --hold 6 ) >"$T/y.log" 2>&1 &
y=$!
{ printf '%s v\n' "${keep[@]}"; printf '%s v\n' "$x"; printf '%s f\n' "$y"; } >"$H"
sleep 2
echo "  X (visible) asks for a 768 MB scanout buffer, $free MB free in pieces"
touch "$T/go-x"
for _ in $(seq 100); do grep -q '^RESULT\|^stopped' "$T/x.log" && break; sleep 0.05; done
sleep 0.3
echo "  Y (in focus) asks for two 256 MB scanout buffers"
touch "$T/go-y"
for _ in $(seq 150); do grep -q '^RESULT' "$T/y.log" && break; sleep 0.2; done
echo "  X: $(grep -o 'count=[0-9]* .*stop=[a-z-]*' "$T/x.log" || tail -1 "$T/x.log")"
echo "  Y: $(grep -o 'count=[0-9]* .*stop=[a-z-]*' "$T/y.log" || tail -1 "$T/y.log")"
klog | grep -E "no window for .*(tradingview|chrome)|room made to place .*(tradingview|chrome)|no place for .*(tradingview|chrome)" |
    sed 's/.*vidmem evict: /  /' | tail -6
gx=$(grep -o ' count=[0-9]*' "$T/x.log" | cut -d= -f2)
gy=$(grep -o ' count=[0-9]*' "$T/y.log" | cut -d= -f2)
[[ ${gx:-1} -eq 0 ]] || fail "X got ${gx:-?} buffers: nothing for Y to be held back by"
[[ ${gy:-0} -ge 2 ]] || fail "Y in focus got ${gy:-0} of 2 buffers"
klog | grep -E "no window for .* of chrome\($y\): nothing could be moved a moment ago" | head -1 |
    grep -q . && fail "Y was turned away for the rest after X's try"
wait $y 2>/dev/null; wait $x 2>/dev/null; x= y=
sleep 3      # one more check of every survivor after the moves
for p in "${keep[@]}"; do kill -INT "$p"; done
for i in $(seq 0 2 $((napps - 1))); do
    wait "${pids[i]}"; rc=$?
    (( rc == 0 )) || fail "app $i exit $rc: $(grep -m1 -E '^ERROR|^RESULT' "$T/p$i.log")"
done
pids=()
kill $pin 2>/dev/null; wait $pin 2>/dev/null; pin=
echo "  survivors: $(for i in $(seq 0 2 $((napps - 1))); do grep -h '^RESULT' "$T/p$i.log"; done | grep -o 'errors=[0-9]*' | sort | uniq -c | tr -s ' ' | tr '\n' ';')"
klog | grep -E 'Xid|BUG:|Oops|general protection|[Aa]ssert' | tail -5
klog | grep -qE 'Xid|BUG:|Oops|general protection|Assertion failed' && fail "kernel log"
(( fails == 0 )) && echo "ROOMRESTTEST PASS" || echo "ROOMRESTTEST FAIL $fails"
