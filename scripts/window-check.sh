#!/bin/sh
# The plugin's real window with the plugin's real sound behind it, under a virtual screen (Linux, a build with
# -DRIEMANN_LINUX_WEB=ON): pictures of it at rest, after a click on Play, and after a host switched the program
# and sent a note. For looking at: .tmp/window/.
#   scripts/window-check.sh build-web/window-check_artefacts/Release/window-check
# SCREEN=1280x672 (a 1920 by 1080 laptop at 150%) shows the shorter window of a small screen; the clicks then miss.
set -e
OUT="$(cd "$(dirname "$0")/.." && pwd)/.tmp/window"
mkdir -p "$OUT"
cat > "$OUT/run.sh" <<'INNER'
#!/bin/sh
openbox >/dev/null 2>&1 &
sleep 1
"$1" --host > "$2/log.txt" 2>&1 &
APP=$!
sleep 10
WID=$(xdotool search --name "Riemann Synth" | tail -1)
eval $(xdotool getwindowgeometry --shell "$WID")
echo "window $WID at $X,$Y, $WIDTH by $HEIGHT" > "$2/where.txt"
OUT="$2"
shot() { import -window root "$OUT/$1.png"; }
shot 1-rest
xdotool mousemove $((X + 92)) $((Y + 358)) click 1          # Play
sleep 2.2
shot 2-playing
xdotool mousemove $((X + 92)) $((Y + 358)) click 1          # Stop
sleep 5
shot 3-host                                                  # by now the "host" picked Glass bell and played a C
kill $APP
wait $APP 2>/dev/null || true
INNER
chmod +x "$OUT/run.sh"
WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 xvfb-run -a -s "-screen 0 ${SCREEN:-1280x800}x24" "$OUT/run.sh" "$1" "$OUT"
ls "$OUT"
