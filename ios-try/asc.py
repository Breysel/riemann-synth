# What the upload needs in Daniel's developer account, through Apple's own interface (App Store Connect API): registers
# the app's and the plugin's ids if they are missing, switches notifications on for the app's, and says whether the app
# itself exists there, which only a person can create.
#
#   python3 -I ios-try/asc.py <AuthKey.p8>      ASC_KEY_ID and ASC_ISSUER_ID in the environment
#
# Prints names and results, never a key. ASC_API: another address than Apple's, for tests/ios_asc.py.
import base64
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

API = os.environ.get("ASC_API", "https://api.appstoreconnect.apple.com")
APP, EXT = "club.brumm.riemann-synth", "club.brumm.riemann-synth.riemann-synthAUv3"


def b64(b):
    return base64.urlsafe_b64encode(b).rstrip(b"=").decode()


def token(key):
    now = int(time.time())
    head = {"alg": "ES256", "kid": os.environ["ASC_KEY_ID"].strip(), "typ": "JWT"}
    body = {"iss": os.environ["ASC_ISSUER_ID"].strip(), "iat": now, "exp": now + 600, "aud": "appstoreconnect-v1"}
    text = f"{b64(json.dumps(head).encode())}.{b64(json.dumps(body).encode())}"
    made = subprocess.run(["openssl", "dgst", "-sha256", "-sign", key], input=text.encode(), capture_output=True)
    if made.returncode:
        sys.exit("ASC_KEY_P8 is not a key: paste the whole text of the .p8 file, from BEGIN to END.")
    der, at, parts = made.stdout, 2, []  # openssl gives the two numbers in DER, the token wants 32 bytes each
    for _ in range(2):
        n = der[at + 1]
        parts.append(der[at + 2 : at + 2 + n].lstrip(b"\0").rjust(32, b"\0"))
        at += 2 + n
    return f"{text}.{b64(b''.join(parts))}"


def ask(method, path, body=None):
    r = urllib.request.Request(API + path, method=method, data=json.dumps(body).encode() if body else None,
                               headers={"Authorization": f"Bearer {TOKEN}", "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(r, timeout=60) as answer:
            return json.loads(answer.read() or b"{}")
    except urllib.error.HTTPError as e:
        text = e.read().decode(errors="replace")
        if e.code == 401:
            sys.exit("Apple does not know this key: ASC_KEY_ID, ASC_ISSUER_ID and ASC_KEY_P8 must come from the same key, and it must not be revoked.")
        if e.code == 403:
            sys.exit(f"Apple refuses this key ({method} {path}): it needs Admin access, and the newest developer agreement must be accepted at developer.apple.com/account.\n{text[:600]}")
        sys.exit(f"Apple answered {e.code} to {method} {path}:\n{text[:1000]}")


def find(kind, field, value):
    found = ask("GET", f"/v1/{kind}?" + urllib.parse.urlencode({f"filter[{field}]": value, "limit": 200}))["data"]
    return next((x for x in found if x["attributes"][field] == value), None)  # Apple's filter also finds longer ids


TOKEN = token(sys.argv[1])
ids = {}
for name, identifier in (("Riemann Synth", APP), ("Riemann Synth AUv3", EXT)):
    it = find("bundleIds", "identifier", identifier)
    if it is None:
        it = ask("POST", "/v1/bundleIds", {"data": {"type": "bundleIds", "attributes": {"identifier": identifier, "name": name, "platform": "IOS"}}})["data"]
        print(f"registered {identifier}")
    else:
        print(f"{identifier} is registered")
    ids[identifier] = it["id"]

can = {c["attributes"]["capabilityType"] for c in ask("GET", f"/v1/bundleIds/{ids[APP]}/bundleIdCapabilities")["data"]}
if "PUSH_NOTIFICATIONS" not in can:
    ask("POST", "/v1/bundleIdCapabilities", {"data": {"type": "bundleIdCapabilities", "attributes": {"capabilityType": "PUSH_NOTIFICATIONS"},
                                                      "relationships": {"bundleId": {"data": {"type": "bundleIds", "id": ids[APP]}}}}})
    print("switched notifications on for the app")
else:
    print("notifications are on for the app")

app = find("apps", "bundleId", APP)
if app is None:
    sys.exit(f"The ids are registered, the app itself is missing: App Store Connect > Apps > + > New App, with the bundle ID {APP}. Then run this again.")
print(f"the app is there: {app['attributes']['name']}")
