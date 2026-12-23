#!/bin/sh
# The plugin's window under stress (tests/stress/window/window_stress.cpp) on a virtual screen, headless. Fails (exit
# non-zero) if a check failed, the program crashed or hung, or its stderr has a JUCE assertion, a JUCE leak report or
# a sanitizer report. The whole run is cut off after $BUDGET seconds (default 590).
#
#   tests/stress/window/run.sh <path to window-stress> [its options, e.g. --cycles=200 --idle=120 --allow=1.fds]
#
# Output, log and pictures: $OUT (default .tmp/window-stress/ in the repository, which git ignores).
# Needs Xvfb (xvfb), and for the pictures ImageMagick's import.
set -u
BIN="$1"
shift
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
OUT="${OUT:-$ROOT/.tmp/window-stress}"
BUDGET="${BUDGET:-590}"
mkdir -p "$OUT"
rm -f "$OUT"/*.png "$OUT"/out.txt "$OUT"/err.txt

# a screen of our own: two windows of 988 by 681 side by side
N=90
while [ -e "/tmp/.X$N-lock" ] || [ -e "/tmp/.X11-unix/X$N" ]; do N=$((N + 1)); done
Xvfb ":$N" -screen 0 2000x800x24 -nolisten tcp >"$OUT/xvfb.log" 2>&1 &
XVFB=$!
trap 'kill $XVFB 2>/dev/null' EXIT INT TERM
i=0
while [ ! -e "/tmp/.X11-unix/X$N" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done

export DISPLAY=":$N" WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
# WebKit and GTK leak by design at exit; leaks are not what this looks for (JUCE's own leak detector still reports)
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0:exitcode=86}" UBSAN_OPTIONS="${UBSAN_OPTIONS:-print_stacktrace=1}"

# a home of its own for the plugin's settings file, and a stand-in for the browser that writes down what it is asked to
# open (2.window-open)
rm -rf "$OUT/home" "$OUT/bin" "$OUT/opened.txt"
mkdir -p "$OUT/home" "$OUT/bin"
printf '#!/bin/sh\necho "$1" >>"$OPENED"\n' >"$OUT/bin/xdg-open"
chmod +x "$OUT/bin/xdg-open"
export HOME="$OUT/home" OPENED="$OUT/opened.txt" PATH="$OUT/bin:$PATH"

START=$(date +%s)
# timeout puts the program and its web views' helper processes in one process group, and ends all of them on time
timeout -k 10 "$BUDGET" "$BIN" --shots="$OUT" --budget=$((BUDGET - 15)) "$@" >"$OUT/out.txt" 2>"$OUT/err.txt" &
GROUP=$!
wait $GROUP
CODE=$?
kill -TERM -- "-$GROUP" 2>/dev/null # helpers left behind by a crash
END=$(date +%s)

cat "$OUT/out.txt"
echo
ERR="$OUT/err.txt"
ASSERTS=$(grep -c "JUCE Assertion failure" "$ERR")
LEAKS=$(grep -c "Leaked objects detected" "$ERR")
ASAN=$(grep -c -E "ERROR: (AddressSanitizer|LeakSanitizer)" "$ERR")
UBSAN=$(grep -c "runtime error:" "$ERR")
echo "--- stderr ($ERR): $ASSERTS JUCE assertions, $LEAKS JUCE leak reports, $ASAN AddressSanitizer reports, $UBSAN UndefinedBehaviorSanitizer reports"
if [ "$ASSERTS" -gt 0 ]; then
  echo "JUCE assertions, by place (the [step] before each says during what):"
  grep -o "JUCE Assertion failure in .*" "$ERR" | sort | uniq -c | sort -rn
fi
if [ "$LEAKS" -gt 0 ]; then
  grep -A3 "Leaked objects detected" "$ERR" | head -40
fi
if [ "$UBSAN" -gt 0 ]; then
  echo "UndefinedBehaviorSanitizer, by place:"
  grep -o "[^ ]*: runtime error: .*" "$ERR" | sed 's/^.*riemann-synth\///' | sort | uniq -c | sort -rn | head -40
fi
if [ "$ASAN" -gt 0 ]; then
  echo "AddressSanitizer (first frames of each report):"
  grep -A8 -E "ERROR: (AddressSanitizer|LeakSanitizer)" "$ERR" | head -60
fi

REASONS=""
case $CODE in
  0) ;;
  1) REASONS="$REASONS checks-failed" ;;
  3) REASONS="$REASONS hang" ;;
  86) REASONS="$REASONS stopped-by-address-sanitizer" ;;
  124 | 137) REASONS="$REASONS over-time-budget-${BUDGET}s" ;;
  *) REASONS="$REASONS crashed-exit-$CODE(see the last [step] in $ERR)" ;;
esac
[ "$ASSERTS" -gt 0 ] && REASONS="$REASONS juce-assertions"
[ "$LEAKS" -gt 0 ] && REASONS="$REASONS juce-leaks"
[ "$ASAN" -gt 0 ] && REASONS="$REASONS asan"
[ "$UBSAN" -gt 0 ] && REASONS="$REASONS ubsan"
if [ -z "$REASONS" ]; then
  echo "WINDOW STRESS: PASS in $((END - START)) s"
  exit 0
fi
echo "WINDOW STRESS: FAIL ($REASONS ) in $((END - START)) s, exit code $CODE"
exit 1
