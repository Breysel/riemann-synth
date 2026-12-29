#!/bin/bash
# The app and the plugin inside it in an iPad or an iPhone simulator, on a throwaway GitHub Mac (club.sh changes its
# network). Pictures, timings, memory and the system's complaints go to OUT; exits 1 if a test failed.
#
#   ios-try/run.sh <Riemann Synth.app> <RiemannHost.app> <RiemannHost.xcodeproj> <host derived data> <out> <ipad|iphone>
set -uo pipefail
APP=$1 HOST=$2 PROJ=$3 DD=$4 OUT=$5 KIND=$6
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
SYNTH_ID=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$APP/Info.plist")
HOST_ID=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$HOST/Info.plist")
FAILED=()
# before anything here opens the synth: brumm.club is our stand-in, or nothing runs
ROOT_CERT=$("$HERE/club.sh" "$OUT") || exit 1

say() { echo "== $(date +%H:%M:%S) $*"; }
limit() { perl -e 'alarm shift; exec @ARGV' "$@"; } # seconds, command: no step may hang the run
shot() { limit 60 xcrun simctl io "$UDID" screenshot --type=png "$OUT/$1.png" >/dev/null 2>&1 && say "picture $1"; }
wait_for() { # file, text, seconds
  for _ in $(seq 1 $(($3 * 2))); do grep -q "$2" "$1" 2>/dev/null && return 0; sleep 0.5; done
  return 1
}
# Memory as iOS counts it (the physical footprint) of the plugin's process, the web view's three processes, the host
# and the app: a simulator's apps are Mac processes. One call for all of them.
mem() {
  local pids
  pids=$(ps -axo pid=,command= | grep CoreSimulator | grep -E "Riemann Synth|com.apple.WebKit|RiemannHost" | grep -v grep | awk '{print $1}' | tr '\n' ' ')
  {
    echo "-- $1"
    # the time limit is set inside sudo, on footprint itself: a killed sudo would leave footprint holding the pipe
    [ -n "$pids" ] && sudo -n perl -e 'alarm shift; exec @ARGV' 90 footprint $pids >"$OUT/.footprint" 2>&1
    grep -E "Footprint:" "$OUT/.footprint" | sed 's/ *(16384 bytes per page)//'
  } >>"$OUT/$NAME-memory.txt"
}
ui_test() { # name of the log, test
  say "$NAME: $2"
  TEST_RUNNER_RIEMANN_OUT="$OUT" limit 1500 xcodebuild test-without-building \
    -project "$PROJ" -scheme RiemannHost -destination "id=$UDID" -derivedDataPath "$DD" -only-testing:"RiemannHostUITests/$2" \
    -resultBundlePath "$OUT/../$NAME-$1.xcresult" >"$OUT/$NAME-$1.log" 2>&1 || FAILED+=("$NAME $2")
  grep -E "Test Case.*(passed|failed|skipped)|error:" "$OUT/$NAME-$1.log" | head -20
}
fresh() { # the app on a device that never saw it
  limit 60 xcrun simctl terminate "$UDID" "$SYNTH_ID" >/dev/null 2>&1
  limit 60 xcrun simctl uninstall "$UDID" "$SYNTH_ID"
  limit 120 xcrun simctl install "$UDID" "$APP" || FAILED+=("$NAME: the app did not install")
  sleep 3
}
notifier() { # sends the notification a test wrote down (AppTests, notify.json)
  while sleep 0.5; do
    [ -f "$OUT/notify.json" ] || continue
    sleep 0.2
    limit 30 xcrun simctl push "$UDID" "$SYNTH_ID" "$OUT/notify.json" >>"$OUT/$NAME-notified.txt" 2>&1
    rm -f "$OUT/notify.json"
  done
}
host() { # picture name, then the host's arguments
  local pic=$1
  shift
  limit 30 xcrun simctl terminate "$UDID" "$HOST_ID" >/dev/null 2>&1
  limit 60 xcrun simctl launch --stdout="$OUT/$pic.txt" --stderr="$OUT/$pic.err" "$UDID" "$HOST_ID" "$@" >/dev/null
  if wait_for "$OUT/$pic.txt" "instantiate-done\|instantiate-failed\|not-found" 90; then
    sleep 2
    mem "$pic: the plugin loaded, its view not asked for yet"
  fi
  if wait_for "$OUT/$pic.txt" "view-added\|view-none" 60; then
    sleep 10
  else
    say "$pic: no view after a minute"
    FAILED+=("$pic: the plugin's window never came up")
  fi
  mem "$pic: with its view on screen"
  shot "$pic"
  limit 30 xcrun simctl terminate "$UDID" "$HOST_ID" >/dev/null 2>&1
  sleep 2
}

run_device() { # ipad|iphone, udid
  NAME=$1 UDID=$2
  say "$NAME: $(xcrun simctl list devices | grep "$UDID" | sed 's/^ *//')"
  limit 120 xcrun simctl boot "$UDID"
  limit 300 xcrun simctl bootstatus "$UDID" -b >/dev/null || say "$NAME did not finish booting"
  for try in 1 2 3 no; do # just started, it can be too busy for it
    [ $try = no ] && FAILED+=("$NAME does not take the stand-in's certificate")
    limit 120 xcrun simctl keychain "$UDID" add-root-cert "$ROOT_CERT" && break
  done
  # the system log, as it happens: the two programs' own marks, and the plugin's and the web view's errors
  xcrun simctl spawn "$UDID" log stream --style compact --level default \
    --predicate 'eventMessage CONTAINS "RIEMANN"' >"$OUT/$NAME-trace.txt" 2>&1 &
  local trace=$!
  xcrun simctl spawn "$UDID" log stream --style compact --predicate \
    '(process == "Riemann Synth" OR process BEGINSWITH "com.apple.WebKit") AND (messageType == error OR messageType == fault OR eventMessage CONTAINS[c] "sandbox" OR eventMessage CONTAINS[c] "entitle") AND NOT (eventMessage CONTAINS "IOSurfaceQueryTransactionList")' \
    >"$OUT/$NAME-problems.txt" 2>&1 &
  local problems=$!
  notifier &
  local notify=$!
  sleep 2
  fresh
  limit 120 xcrun simctl install "$UDID" "$HOST" || FAILED+=("$NAME: the host did not install")
  sleep 3

  # the app on its own: a web view in an app
  limit 60 xcrun simctl launch --stdout="$OUT/$NAME-app.txt" --stderr="$OUT/$NAME-app.err" "$UDID" "$SYNTH_ID" >/dev/null
  sleep 2
  shot "$NAME-app-first" # dark, not white, until the page is there: on a simulator just started that can take half a minute
  sleep 18
  shot "$NAME-app"
  mem "the app on its own"
  limit 30 xcrun simctl terminate "$UDID" "$SYNTH_ID" >/dev/null 2>&1
  sleep 3

  # the plugin in the host, upright: the whole screen, the first time cold, the second warm; on an iPhone a strip too
  host "$NAME-full-portrait" -layout full -viewDelay 6
  host "$NAME-full-portrait-again" -layout full -viewDelay 6
  [[ $NAME == iphone ]] && host "$NAME-strip-portrait" -layout strip -viewDelay 2

  # a finger on Play, and the iPad turned sideways, in the host; then the app of its own (AppTests), each on a device
  # that never saw it
  ui_test uitest PlayTests
  cat "$OUT/$NAME-play.txt" 2>/dev/null
  for test in testSynth testYes testBlocked; do
    fresh
    ui_test "$test" "AppTests/$test"
  done
  cat "$OUT/$NAME-app-speed.txt"
  grep -q "RIEMANN-AUV3 state app false push off" "$OUT/$NAME-trace.txt" || FAILED+=("$NAME: the window in the host does not know that it is in one")

  kill $trace $problems $notify 2>/dev/null
  python3 -I "$HERE/timing.py" "$OUT/$NAME-trace.txt" >"$OUT/$NAME-timing.txt" 2>&1
  cat "$OUT/$NAME-timing.txt" "$OUT/$NAME-memory.txt"
  say "$NAME: $(wc -l <"$OUT/$NAME-problems.txt") lines of errors and sandbox messages from the plugin and its web view"
  limit 120 xcrun simctl shutdown "$UDID"
}

read -r IPAD IPHONE < <(python3 -I - <<'EOF'
import json, re, subprocess
d = json.loads(subprocess.check_output(["xcrun", "simctl", "list", "devices", "available", "-j"]))["devices"]
ios = sorted((k for k in d if "iOS" in k and d[k]), key=lambda k: [int(x) for x in re.findall(r"\d+", k.split("iOS")[-1])])
devs = d[ios[-1]]
def pick(names, kind):
    for n in names:
        for x in devs:
            if x["name"] == n: return x["udid"]
    for x in devs:
        if x["name"].startswith(kind): return x["udid"]
print(pick(["iPad Air 11-inch (M4)", "iPad Air 11-inch (M3)", "iPad Air 11-inch (M2)", "iPad Pro 11-inch (M4)", "iPad (A16)"], "iPad"),
      pick(["iPhone 17", "iPhone 16", "iPhone 16e", "iPhone 15"], "iPhone"))
EOF
)
limit 120 xcrun simctl shutdown all
[ "$KIND" = ipad ] && run_device ipad "$IPAD" || run_device iphone "$IPHONE"
rm -f "$OUT/.footprint"
ls -la "$OUT"
grep -q riemann-synth.json "$OUT/club.txt" && FAILED+=("brumm.club was asked for news")
[ ${#FAILED[@]} -eq 0 ] && say "all tests passed" && exit 0
printf 'FAILED: %s\n' "${FAILED[@]}" | tee "$OUT/failed.txt"
exit 1
