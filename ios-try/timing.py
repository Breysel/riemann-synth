# Reads the system log lines marked RIEMANN-HOST (the test host) and RIEMANN-AUV3 (the plugin's window) and prints, for
# every launch of the host, how long each step took on the one clock the system log keeps.
import datetime
import re
import sys

LINE = re.compile(r"^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+)\S*\s+\S+\s+(.+?)\[\d+.*?RIEMANN-(HOST|AUV3) (.*)$")

events = []
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    m = LINE.match(line.rstrip("\n"))
    if m:
        t = datetime.datetime.strptime(m.group(1)[:26], "%Y-%m-%d %H:%M:%S.%f")
        events.append((t, m.group(3), m.group(4)))

runs, run = [], None
for t, who, what in events:
    if who == "HOST" and what.startswith("host-start"):
        run = {"start": t, "label": what, "steps": []}
        runs.append(run)
    elif run is not None:
        run["steps"].append((t, who, what))

if not runs:
    print("no host launches in the log")
for r in runs:
    print(r["label"])
    first = {}
    for t, who, what in r["steps"]:
        key = (who, what.split(" ")[0])
        first.setdefault(key, t)
    for (who, name), t in sorted(first.items(), key=lambda kv: kv[1]):
        print(f"  {(t - r['start']).total_seconds() * 1000:8.0f} ms  {'plugin' if who == 'AUV3' else 'host  '}  {name}")
    req = first.get(("HOST", "view-request"))
    for mark, words in (("shown", "the face shown (page already loaded)"), ("drawn", "the face's first frame (page loaded again)")):
        after = [t for (t, who, what) in r["steps"] if who == "AUV3" and what.startswith(mark) and req and t >= req]
        if after:
            print(f"  from asking for the view to {words}: {(after[0] - req).total_seconds() * 1000:.0f} ms")
    loaded = first.get(("HOST", "instantiate-start"))
    any_drawn = first.get(("AUV3", "drawn"))
    if loaded and any_drawn:
        print(f"  from loading the plugin to the face's first frame: {(any_drawn - loaded).total_seconds() * 1000:.0f} ms")
