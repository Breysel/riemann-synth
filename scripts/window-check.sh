#!/bin/sh
# The plugin's real window with the plugin's real sound behind it, under a virtual screen (Linux, a build with
# -DRIEMANN_LINUX_WEB=ON): pictures of it at rest, after a click on Play, and after a host switched the program
# and sent a note; then its corner dragged to 150% and to 60%, double-clicked, dragged again and the window opened anew
# (it remembers), this time with a new version to tell of, then with news, closed three times. For looking at:
# .tmp/window/, with the sizes in sizes.txt and what it asked the browser to open in opened.txt.
#   scripts/window-check.sh build-web/window-check_artefacts/Release/window-check
# SCREEN=1280x672 (a 1920 by 1080 laptop at 150%) shows the smaller window of a small screen.
set -e
OUT="$(cd "$(dirname "$0")/.." && pwd)/.tmp/window"
rm -rf "$OUT"
mkdir -p "$OUT/bin" "$OUT/home"
# a home of its own for the settings file; tests/window.cpp hands the plugin its answers, so brumm.club is not called
printf '#!/bin/sh\necho "$1" >> "%s/opened.txt"\n' "$OUT" > "$OUT/bin/xdg-open"
chmod +x "$OUT/bin/xdg-open"
cat > "$OUT/run.sh" <<'INNER'
#!/bin/sh
OUT="$2"
shot() { import -window root "$OUT/$1.png"; }
# JUCE's Linux web view (in no shipped build) loses its window to an X error in about one opening of seven: once more, then
start() {
  for try in 1 2 3 4 5; do
    "$1" $2 > "$OUT/log.txt" 2>&1 &
    APP=$!
    sleep 10
    where
    if [ "$WIDTH" -gt 100 ]; then return; fi
    stop
  done
  echo "no window in five tries" >> "$OUT/sizes.txt"
  exit 1
}
where() {
  WID=$(xdotool search --name "Riemann Synth" | tail -1)
  eval $(xdotool getwindowgeometry --shell "$WID")
}
size() { sleep 1.5; where; echo "$1: $WIDTH by $HEIGHT" >> "$OUT/sizes.txt"; shot "$1"; }
# a place on the face, in its own pixels (988 by 681)
at() { echo $((X + $1 * WIDTH / 988)) $((Y + $2 * HEIGHT / 681)); }
click() { xdotool mousemove $(at $1 $2) click 1; }
corner() { # to this many percent
  xdotool mousemove $(at 984 677) mousedown 1
  for i in 1 2 3 4 5 6 7 8; do xdotool mousemove $((X + WIDTH + (988 * $1 / 100 - WIDTH) * i / 8 - 4)) $((Y + HEIGHT + (681 * $1 / 100 - HEIGHT) * i / 8 - 4)); sleep 0.08; done
  xdotool mouseup 1
}
stop() { kill $APP; wait $APP 2>/dev/null || true; }
openbox >/dev/null 2>&1 &
sleep 1
start "$1" --host
size 1-rest
click 92 358                    # Play
sleep 2.2
shot 2-playing
click 92 358                    # Stop
sleep 6
shot 3-host                     # by now the "host" picked Glass bell and played a C
corner 150
size 4-corner-150
corner 60
size 5-corner-60
xdotool mousemove $(at 984 677) click --repeat 2 --delay 60 1
size 6-double-click
corner 120
size 7-corner-120
click 941 44                    # Mika
sleep 1
shot 11-mika
click 738 51                    # Write to Daniel
sleep 1
stop
export ANSWER='{"latest":{"version":"99.0","url":"https://brumm.club/learn/riemann-synth#download"},"news":{"id":"quantum-bass","say":"Quantum Bass is out: a bass made from an atom.","link":"Have a look","url":"https://brumm.club/learn/quantum-bass"}}'
start "$1"
size 8-opened-again-version
click 854 39                    # Get it: the version is put away
sleep 1.5
stop
for n in 1 2 3; do               # the news comes back until its x was clicked three times; then Mika wears a 1
  start "$1"
  size 9-opened-again-news-$n
  click 887 23
  sleep 1.5
  shot 10-news-closed-$n
  if [ $n -lt 3 ]; then stop; fi
done
click 941 44                    # Mika: both are there again, and the 1 is gone
sleep 1
shot 12-mika-all
click 802 64                    # the news's link
sleep 1
stop
INNER
chmod +x "$OUT/run.sh"
PATH="$OUT/bin:$PATH" HOME="$OUT/home" WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
  xvfb-run -a -s "-screen 0 ${SCREEN:-1600x1100}x24" "$OUT/run.sh" "$1" "$OUT"
cat "$OUT/sizes.txt" "$OUT/opened.txt" "$OUT/log.txt" "$OUT/home/.config/Riemann Synth/Riemann Synth.settings"
