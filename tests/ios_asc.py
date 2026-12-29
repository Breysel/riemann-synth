# ios-try/asc.py against a stand-in for Apple: the signature, an empty account, one that is ready, a key that is none.
#
#   python3 tests/ios_asc.py
import base64
import http.server
import json
import os
import subprocess
import sys
import tempfile
import threading
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
APP, EXT = "club.brumm.riemann-synth", "club.brumm.riemann-synth.riemann-synthAUv3"
folder = tempfile.mkdtemp()
key, public = f"{folder}/key.p8", f"{folder}/key.pub"
subprocess.run(f"openssl ecparam -name prime256v1 -genkey -noout | openssl pkcs8 -topk8 -nocrypt -out {key} && openssl ec -in {key} -pubout -out {public}", shell=True, check=True, capture_output=True)
account = {"bundleIds": [], "capabilities": [], "apps": []}
asked = []


def signed(token):
    text, _, sig = token.rpartition(".")
    raw = base64.urlsafe_b64decode(sig + "==")
    if len(raw) != 64:
        return False

    def number(b):
        b = b.lstrip(b"\0")
        b = b"\0" + b if b[0] >= 0x80 else b
        return bytes([2, len(b)]) + b

    body = number(raw[:32]) + number(raw[32:])
    with open(f"{folder}/sig", "wb") as f:
        f.write(bytes([48, len(body)]) + body)
    return subprocess.run(["openssl", "dgst", "-sha256", "-verify", public, "-signature", f"{folder}/sig"], input=text.encode(), capture_output=True).returncode == 0


class Apple(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def answer(self, code, data):
        self.send_response(code)
        self.end_headers()
        self.wfile.write(json.dumps({"data": data}).encode())

    def do_GET(self):
        self.take(None)

    def do_POST(self):
        self.take(json.loads(self.rfile.read(int(self.headers["Content-Length"])))["data"])

    def take(self, body):
        url = urllib.parse.urlparse(self.path)
        asked.append(f"{self.command} {url.path}")
        if not signed(self.headers["Authorization"].removeprefix("Bearer ")):
            return self.answer(401, [])
        if self.command == "GET" and url.path.endswith("bundleIdCapabilities"):
            return self.answer(200, [{"attributes": {"capabilityType": c}} for c in account["capabilities"]])
        if self.command == "GET":  # finds longer ids too, as Apple's does
            value = next(v[0] for k, v in urllib.parse.parse_qs(url.query).items() if k.startswith("filter"))
            return self.answer(200, [x for x in reversed(account[url.path.split("/")[-1]]) if any(str(a).startswith(value) for a in x["attributes"].values())])
        if url.path == "/v1/bundleIds":
            account["bundleIds"].append({"id": f"id{len(account['bundleIds'])}", "attributes": body["attributes"]})
            return self.answer(201, account["bundleIds"][-1])
        assert body["relationships"]["bundleId"]["data"]["id"] == next(x["id"] for x in account["bundleIds"] if x["attributes"]["identifier"] == APP)
        account["capabilities"].append(body["attributes"]["capabilityType"])
        self.answer(201, {})


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Apple)
threading.Thread(target=server.serve_forever, daemon=True).start()
env = {**os.environ, "ASC_API": f"http://127.0.0.1:{server.server_port}", "ASC_KEY_ID": "KEY1234567", "ASC_ISSUER_ID": "11111111-2222-3333-4444-555555555555", "no_proxy": "127.0.0.1"}
failed = 0


def check(what, ok, more=""):
    global failed
    print(f"{'ok  ' if ok else 'FAIL'} {what}{'' if ok else f': {more}'}")
    failed += not ok


def asc(file):
    asked.clear()
    r = subprocess.run([sys.executable, "-I", f"{HERE}/../ios-try/asc.py", file], env=env, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


code, said = asc(key)
check("an empty account: both ids registered, notifications on for the app's", [x["attributes"]["identifier"] for x in account["bundleIds"]] == [APP, EXT] and account["capabilities"] == ["PUSH_NOTIFICATIONS"], said)
check("it stops and says that the app is missing", code == 1 and "New App" in said, said)
account["apps"].append({"id": "1", "attributes": {"bundleId": APP, "name": "Riemann Synth"}})
code, said = asc(key)
check("the account is ready: nothing is changed", code == 0 and not [a for a in asked if a.startswith("POST")] and "the app is there" in said, said)
bad = 0
for _ in range(40):  # now and then one of a signature's two numbers is short: it must still take 32 bytes
    code, said = asc(key)
    bad += code != 0
check("the signature holds, 40 times over", bad == 0, said)
with open(f"{folder}/other.p8", "w") as f:
    f.write("not a key")
code, said = asc(f"{folder}/other.p8")
check("no key: one plain sentence", code == 1 and said.startswith("ASC_KEY_P8 is not a key"), said)
sys.exit(failed > 0)
