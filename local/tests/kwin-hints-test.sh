#!/bin/bash
# The KWin hint script (kwin-vram-hints) in a KWin of its own: no GPU, no
# driver, no root; the table goes to a file of the test's (HintsUrl), so it
# can run next to a desktop. X11 windows through the nested KWin's Xwayland
# (xwin): what each one makes of the table.
#   1. A game: a managed fullscreen window. Wanted "<pid> f g".
#   2. An overlay over it (problem #20: exiled-exchange-2 over Path of Exile
#      2): an override-redirect window over the whole screen. Wanted: the game
#      still "f g", the overlay "v" and no "g" (before: the overlay "f g", the
#      game "h" for hours).
#   3. A fullscreen X11 game of its own (unmanaged, over a normal window, as
#      Superposition maps one): "f g", the window under it "h".
#   4. An overlay with no game: an unmanaged window over the whole screen with
#      a window role (Electron's "browser-window"), over the active normal window:
#      the normal window "f", the overlay "v" (before: the overlay "f g", the
#      window in focus "h").
# Ends with KWINHINTSTEST PASS|FAIL.
#   ./kwin-hints-test.sh
cd "$(dirname "$0")" || exit 1
HERE=$PWD
SRC=${KWIN_HINTS_DIR:-$HERE/../kwin-vram-hints}     # the script under test
T=$(mktemp -d /tmp/kwin-hints-test.XXXX)
fails=0
fail() { echo "  FAIL: $*"; fails=$((fails + 1)); }
[[ -x ./xwin ]] || gcc -O2 -Wall -o xwin xwin.c -lX11 || { echo "KWINHINTSTEST FAIL (xwin)"; exit 1; }
command -v kwin_wayland >/dev/null || { echo "KWINHINTSTEST FAIL (no kwin_wayland)"; exit 1; }

# The session: KWin with Xwayland, its own config and data (the script
# enabled, the table to $T/hints), on a D-Bus of its own.
cat >"$T/run.sh" <<EOF
#!/bin/bash
export XDG_CONFIG_HOME=$T/config XDG_DATA_HOME=$T/data QML_XHR_ALLOW_FILE_WRITE=1
mkdir -p \$XDG_CONFIG_HOME \$XDG_DATA_HOME/kwin/scripts \$XDG_DATA_HOME/kwin-wayland/scripts
printf '[Plugins]\nnvidia-vram-hintsEnabled=true\n\n[Script-nvidia-vram-hints]\nHintsUrl=file://$T/hints\n' >\$XDG_CONFIG_HOME/kwinrc
cp -r $SRC \$XDG_DATA_HOME/kwin/scripts/nvidia-vram-hints
cp -r $SRC \$XDG_DATA_HOME/kwin-wayland/scripts/nvidia-vram-hints
before=\$(ls /tmp/.X11-unix)
kwin_wayland --virtual --xwayland --socket kwin-hints-test-\$\$ --width 1920 --height 1080 >$T/kwin.log 2>&1 &
k=\$!
for i in \$(seq 100); do
    d=\$(comm -13 <(echo "\$before") <(ls /tmp/.X11-unix) | head -1)
    [[ -n \$d ]] && break
    sleep 0.1
done
[[ -n \$d ]] || { echo "SESSION no Xwayland"; kill \$k; exit 1; }
echo "SESSION display :\${d#X}"
export DISPLAY=:\${d#X}
sleep 2
wait_table() { for i in \$(seq 40); do grep -q "^\$1 " $T/hints 2>/dev/null && return; sleep 0.1; done; }
table() { sleep 1.5; echo "TABLE \$1"; sed 's/^/  /' $T/hints; }

$HERE/xwin --fullscreen >$T/game.log & g=\$!
echo "GAME \$g"; wait_table \$g; table "1 game"
$HERE/xwin --override >$T/overlay.log & o=\$!
echo "OVERLAY \$o"; wait_table \$o; table "2 game+overlay"
kill \$o \$g; sleep 0.5
$HERE/xwin --normal >$T/normal.log & n=\$!
sleep 1
$HERE/xwin --override >$T/x11game.log & x=\$!
echo "NORMAL \$n"; echo "X11GAME \$x"; wait_table \$x; table "3 x11 game"
kill \$x; sleep 0.5
$HERE/xwin --override --role browser-window >$T/overlay2.log & v=\$!
echo "OVERLAY2 \$v"; wait_table \$v; table "4 overlay alone"
kill \$v \$n; sleep 0.5
kill \$k; wait \$k 2>/dev/null
EOF
chmod +x "$T/run.sh"
timeout 60 dbus-run-session -- "$T/run.sh" >"$T/out" 2>&1
grep -q '^SESSION display' "$T/out" || { echo "  KWin did not start: $(tail -3 "$T/kwin.log" | tr '\n' ' ')"; echo "KWINHINTSTEST FAIL 1"; rm -rf "$T"; exit 0; }
g=$(sed -n 's/^GAME //p' "$T/out"); o=$(sed -n 's/^OVERLAY //p' "$T/out")
n=$(sed -n 's/^NORMAL //p' "$T/out"); x=$(sed -n 's/^X11GAME //p' "$T/out")
v=$(sed -n 's/^OVERLAY2 //p' "$T/out")
sect() { awk -v s="TABLE $1" '$0 == s {on = 1; next} /^TABLE / {on = 0} on' "$T/out"; }
has() { sect "$1" | grep -qx "  $2"; }     # has SECTION "PID STATE[ g]"
echo "  1. a game:"; sect "1 game"
has "1 game" "$g f g" || fail "1: the game is not \"$g f g\""
echo "  2. an overlay over the game:"; sect "2 game+overlay"
has "2 game+overlay" "$g f g" || fail "2: the game is not \"$g f g\" under the overlay"
has "2 game+overlay" "$o v" || fail "2: the overlay is not \"$o v\""
echo "  3. an X11 fullscreen game over a normal window:"; sect "3 x11 game"
has "3 x11 game" "$x f g" || fail "3: the X11 game is not \"$x f g\""
has "3 x11 game" "$n h" || fail "3: the window under it is not \"$n h\""
echo "  4. an overlay with a window role over a normal window:"; sect "4 overlay alone"
has "4 overlay alone" "$n f" || fail "4: the normal window is not \"$n f\" under the overlay"
has "4 overlay alone" "$v v" || fail "4: the overlay is not \"$v v\""
rm -rf "$T"
(( fails == 0 )) && echo "KWINHINTSTEST PASS" || echo "KWINHINTSTEST FAIL $fails"
