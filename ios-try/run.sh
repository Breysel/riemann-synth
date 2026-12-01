#!/bin/bash
# The iOS experiment's runs (branch ios-auv3-try), on a GitHub macOS runner: the app and the plugin inside it, in an
# iPad and an iPhone simulator. Pictures, timings, memory and the system's complaints go to OUT.
#
#   ios-try/run.sh <Riemann Synth.app> <RiemannHost.app> <RiemannHost.xcodeproj> <host derived data> <out>
set -uo pipefail
APP=$1 HOST=$2 PROJ=$3 DD=$4 OUT=$5
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
SYNTH_ID=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$APP/Info.plist")
HOST_ID=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$HOST/Info.plist")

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
  # the system log, as it happens: the two programs' own marks, and the plugin's and the web view's errors
  xcrun simctl spawn "$UDID" log stream --style compact --level default \
    --predicate 'eventMessage CONTAINS "RIEMANN"' >"$OUT/$NAME-trace.txt" 2>&1 &
  local trace=$!
  xcrun simctl spawn "$UDID" log stream --style compact --predicate \
    '(process == "Riemann Synth" OR process BEGINSWITH "com.apple.WebKit") AND (messageType == error OR messageType == fault OR eventMessage CONTAINS[c] "sandbox" OR eventMessage CONTAINS[c] "entitle") AND NOT (eventMessage CONTAINS "IOSurfaceQueryTransactionList")' \
    >"$OUT/$NAME-problems.txt" 2>&1 &
  local problems=$!
  sleep 2
  limit 120 xcrun simctl install "$UDID" "$APP" || say "the app did not install"
  limit 120 xcrun simctl install "$UDID" "$HOST" || say "the host did not install"
  sleep 3

  # the app on its own: a web view in an app
  limit 60 xcrun simctl launch --stdout="$OUT/$NAME-app.txt" --stderr="$OUT/$NAME-app.err" "$UDID" "$SYNTH_ID" >/dev/null
  sleep 20
  shot "$NAME-app"
  mem "the app on its own"
  limit 30 xcrun simctl terminate "$UDID" "$SYNTH_ID" >/dev/null 2>&1
  sleep 3

  # the plugin in the host, upright: the whole screen, the first time cold, the second warm; on an iPhone a strip too
  host "$NAME-full-portrait" -layout full -viewDelay 6
  host "$NAME-full-portrait-again" -layout full -viewDelay 6
  [[ $NAME == iphone ]] && host "$NAME-strip-portrait" -layout strip -viewDelay 2

  # a finger on Play, and the iPad turned sideways, through Apple's UI testing
  say "$NAME: UI test"
  TEST_RUNNER_RIEMANN_OUT="$OUT" limit 900 xcodebuild test-without-building \
    -project "$PROJ" -scheme RiemannHost -destination "id=$UDID" -derivedDataPath "$DD" \
    -resultBundlePath "$OUT/../$NAME-uitest.xcresult" >"$OUT/$NAME-uitest.log" 2>&1
  say "$NAME: UI test exit $?"
  grep -E "Test Case|error:|skipped" "$OUT/$NAME-uitest.log" | head -20
  cat "$OUT/$NAME-play.txt" 2>/dev/null

  kill $trace $problems 2>/dev/null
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
print(pick(["iPad Air 11-inch (M3)", "iPad Air 11-inch (M2)", "iPad Pro 11-inch (M4)", "iPad (A16)"], "iPad"),
      pick(["iPhone 17", "iPhone 16", "iPhone 16e", "iPhone 15"], "iPhone"))
EOF
)
limit 120 xcrun simctl shutdown all
run_device iphone "$IPHONE"
run_device ipad "$IPAD"
rm -f "$OUT/.footprint"
ls -la "$OUT"
