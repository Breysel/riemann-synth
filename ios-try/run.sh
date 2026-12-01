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

say() { echo "== $*"; }
shot() { xcrun simctl io "$UDID" screenshot --type=png "$OUT/$1.png" >/dev/null 2>&1 && say "picture $1"; }
wait_for() { # file, text, seconds
  for _ in $(seq 1 $(($3 * 2))); do grep -q "$2" "$1" 2>/dev/null && return 0; sleep 0.5; done
  return 1
}
# the plugin's process, the web view's processes and the host, as the Mac sees them (a simulator's apps are Mac processes)
mem() {
  {
    echo "-- $1"
    ps -axo pid=,rss=,command= | grep CoreSimulator | grep -E "Riemann|WebKit|RiemannHost" | grep -v grep |
      while read -r pid rss cmd; do
        printf "%8s KB resident  pid %-6s %s\n" "$rss" "$pid" "$(echo "$cmd" | awk -F/ '{print $(NF-1)"/"$NF}' | cut -c1-90)"
        sudo -n footprint "$pid" 2>/dev/null | grep -iE "footprint" | head -2 | sed 's/^/                 /'
      done
  } >>"$OUT/$NAME-memory.txt"
}
host() { # picture name, then the host's arguments
  local pic=$1
  shift
  xcrun simctl terminate "$UDID" "$HOST_ID" >/dev/null 2>&1
  xcrun simctl launch --stdout="$OUT/$pic.txt" --stderr="$OUT/$pic.err" "$UDID" "$HOST_ID" "$@" >/dev/null
  if wait_for "$OUT/$pic.txt" "instantiate-done\|instantiate-failed\|not-found" 90; then
    sleep 3
    mem "$pic: the plugin loaded, before the host asks for its view"
  fi
  if wait_for "$OUT/$pic.txt" "view-added\|view-none" 60; then
    sleep 12
  else
    say "$pic: no view after a minute"
  fi
  mem "$pic: with its view on screen"
  shot "$pic"
  xcrun simctl terminate "$UDID" "$HOST_ID" >/dev/null 2>&1
  sleep 2
}

run_device() { # ipad|iphone, udid
  NAME=$1 UDID=$2
  say "$NAME: $(xcrun simctl list devices | grep "$UDID" | sed 's/^ *//')"
  xcrun simctl boot "$UDID"
  xcrun simctl bootstatus "$UDID" -b >/dev/null
  SINCE=$(date '+%Y-%m-%d %H:%M:%S')
  xcrun simctl install "$UDID" "$APP" || say "the app did not install"
  xcrun simctl install "$UDID" "$HOST" || say "the host did not install"
  sleep 3

  # the app on its own: a web view in an app
  xcrun simctl launch --stdout="$OUT/$NAME-app.txt" --stderr="$OUT/$NAME-app.err" "$UDID" "$SYNTH_ID" >/dev/null
  sleep 20
  shot "$NAME-app"
  mem "the app on its own"
  xcrun simctl terminate "$UDID" "$SYNTH_ID" >/dev/null 2>&1
  sleep 3

  # the plugin in the host: whole screen, upright; the first time is cold, the second warm
  host "$NAME-full-portrait" -layout full -viewDelay 6
  host "$NAME-full-portrait-again" -layout full -viewDelay 6
  if [[ $NAME == ipad ]]; then
    host "$NAME-full-landscape" -layout full -orient landscape -viewDelay 2
    host "$NAME-strip-landscape" -layout strip -orient landscape -viewDelay 2
  else
    host "$NAME-strip-portrait" -layout strip -viewDelay 2
  fi

  xcrun simctl spawn "$UDID" log show --start "$SINCE" --style compact --predicate 'eventMessage CONTAINS "RIEMANN"' \
    >"$OUT/$NAME-trace.txt" 2>&1
  python3 -I "$HERE/timing.py" "$OUT/$NAME-trace.txt" >"$OUT/$NAME-timing.txt" 2>&1
  cat "$OUT/$NAME-timing.txt"
  xcrun simctl spawn "$UDID" log show --start "$SINCE" --style compact --predicate \
    '(process CONTAINS "Riemann" OR process CONTAINS "WebKit" OR process CONTAINS "WebContent" OR process == "pkd" OR process == "runningboardd") AND (messageType == error OR messageType == fault OR eventMessage CONTAINS[c] "sandbox" OR eventMessage CONTAINS[c] "entitle" OR eventMessage CONTAINS[c] "deny")' \
    >"$OUT/$NAME-problems.txt" 2>&1
  say "$NAME: $(wc -l <"$OUT/$NAME-problems.txt") lines of errors and sandbox messages"

  # a finger on Play, through Apple's UI testing
  TEST_RUNNER_RIEMANN_OUT="$OUT" TEST_RUNNER_RIEMANN_PLAY_AT="${PLAY_AT:-}" xcodebuild test-without-building \
    -project "$PROJ" -scheme RiemannHost -destination "id=$UDID" -derivedDataPath "$DD" \
    -resultBundlePath "$OUT/$NAME-uitest.xcresult" >"$OUT/$NAME-uitest.log" 2>&1
  say "$NAME: UI test exit $?"
  cat "$OUT/$NAME-play.txt" 2>/dev/null

  xcrun simctl shutdown "$UDID"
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
run_device ipad "$IPAD"
run_device iphone "$IPHONE"
ls -la "$OUT"
