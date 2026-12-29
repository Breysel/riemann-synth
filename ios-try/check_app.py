# Looks over the app for real devices for what App Store Connect refuses an upload for, and for what the app promises.
# Prints every finding, exits 1 if one is wrong.
#
#   python3 -I ios-try/check_app.py "<Riemann Synth.app>" <build number> [store]
#
# store: the app comes out of the export, signed for the App Store: its signature is looked at too.
import json
import os
import plistlib
import re
import subprocess
import sys

APP, BUILD, STORE = sys.argv[1], sys.argv[2], "store" in sys.argv[3:]
EXT = os.path.join(APP, "PlugIns", "Riemann Synth.appex")
BOTH = (("the app", APP), ("the plugin", EXT))
ID = "club.brumm.riemann-synth"
wrong = []


def check(what, ok, found=""):
    print(f"{'ok   ' if ok else 'WRONG'} {what}{f': {found}' if found != '' else ''}")
    if not ok:
        wrong.append(what)


def run(*command):
    return subprocess.run(command, capture_output=True, text=True, errors="replace").stdout


def plist(path):
    with open(path, "rb") as f:
        return plistlib.load(f)


def turns(p, key):
    return [t.replace("UIInterfaceOrientation", "") for t in p.get(key, p.get("UISupportedInterfaceOrientations", []))]


check("the plugin sits inside the app", os.path.isdir(EXT))
app, ext = plist(f"{APP}/Info.plist"), plist(f"{EXT}/Info.plist")

# ---------- who it is ----------
check("the app's id", app["CFBundleIdentifier"] == ID, app["CFBundleIdentifier"])
check("the plugin's id is the app's and one word more", ext["CFBundleIdentifier"] == f"{ID}.riemann-synthAUv3", ext["CFBundleIdentifier"])
for who, p in (("the app", app), ("the plugin", ext)):
    check(f"{who}'s name", p.get("CFBundleDisplayName") == "Riemann Synth", p.get("CFBundleDisplayName"))
    check(f"{who} is built for devices", p.get("CFBundleSupportedPlatforms") == ["iPhoneOS"], p.get("CFBundleSupportedPlatforms"))
    check(f"{who} is built with the iOS 26 SDK or later (Apple's rule since 28 Apr 2026)", int((re.findall(r"\d+", p.get("DTSDKName", "")) or [0])[0]) >= 26, p.get("DTSDKName"))
    check(f"{who} runs on iPhone and iPad", sorted(p.get("UIDeviceFamily", [])) == [1, 2], p.get("UIDeviceFamily"))
    check(f"{who} names no licence but its own", "GPL" not in p.get("NSHumanReadableCopyright", ""), p.get("NSHumanReadableCopyright", "none"))
check("the version", re.fullmatch(r"\d+\.\d+\.\d+", app["CFBundleShortVersionString"]) is not None, app["CFBundleShortVersionString"])
check("the build number", app["CFBundleVersion"] == BUILD and re.fullmatch(r"\d+(\.\d+){0,2}", BUILD) is not None, app["CFBundleVersion"])
for key in ("CFBundleShortVersionString", "CFBundleVersion", "MinimumOSVersion"):
    check(f"{key} is the same in the app and the plugin", app.get(key) == ext.get(key), f"{app.get(key)}, {ext.get(key)}")

# ---------- what Apple asks ----------
check("no encryption to declare", app.get("ITSAppUsesNonExemptEncryption") is False, app.get("ITSAppUsesNonExemptEncryption"))
check("a launch screen", os.path.isdir(f"{APP}/{app.get('UILaunchStoryboardName')}.storyboardc"), app.get("UILaunchStoryboardName"))
phone, pad = turns(app, "UISupportedInterfaceOrientations"), turns(app, "UISupportedInterfaceOrientations~ipad")
check("the iPhone turns", {"Portrait", "LandscapeLeft", "LandscapeRight"} <= set(phone), ", ".join(phone))
check("the iPad turns all four ways (it may share its screen)", len(set(pad)) == 4, ", ".join(pad))
check("no background modes", not app.get("UIBackgroundModes"), app.get("UIBackgroundModes", "none"))
asks = [k for k in list(app) + list(ext) if k.endswith("UsageDescription")]
check("asks for no microphone, Bluetooth or anything of the kind", not asks, ", ".join(asks) or "nothing")
part = ext["NSExtension"]["NSExtensionAttributes"]["AudioComponents"][0]
check("an instrument, by its three codes", (part["type"], part["subtype"], part["manufacturer"]) == ("aumu", "Rsyn", "Brsl"), f"{part['type']} {part['subtype']} {part['manufacturer']}, {part['name']}")

# ---------- the icon ----------
primary = app.get("CFBundleIcons", {}).get("CFBundlePrimaryIcon", {})
check("the icon is named", primary.get("CFBundleIconName") == "AppIcon", primary.get("CFBundleIconName"))
for file in ("AppIcon60x60@2x.png", "AppIcon76x76@2x~ipad.png"):
    check(f"the icon as a file, {file}", os.path.isfile(f"{APP}/{file}"))
try:
    assets = [a for a in json.loads(run("xcrun", "assetutil", "--info", f"{APP}/Assets.car")) if a.get("Name") == "AppIcon"]
except ValueError:
    assets = []
big = [a for a in assets if a.get("PixelWidth") == 1024]
check("the App Store's icon, 1024 by 1024", bool(big), sorted({a["PixelWidth"] for a in assets if a.get("PixelWidth")}))
check("it has no transparency", bool(big) and all(a.get("Opaque", True) for a in big))

# ---------- the programs ----------
REASON = {  # Apple's list of calls that need a declared reason, as far as such a program could contain them
    "FileTimestamp": r"^_(stat|fstat|fstatat|lstat|getattrlist|getattrlistbulk|fgetattrlist|getattrlistat|NSFileModificationDate|NSFileCreationDate|NSURLContentModificationDateKey|NSURLCreationDateKey)(\$INODE64)?$",
    "SystemBootTime": r"^_mach_absolute_time$|^systemUptime$",
    "DiskSpace": r"^_(statfs|statvfs|fstatfs|fstatvfs|NSFileSystemFreeSize|NSFileSystemSize|NSURLVolumeAvailableCapacity\w*)(\$INODE64)?$",
    "UserDefaults": r"^_OBJC_CLASS_\$_NSUserDefaults$",
    "ActiveKeyboards": r"^activeInputModes$",
}
PRIVATE = r"requestRecordPermission|OBJC_CLASS_\$_(?:AVCaptureDevice|AVAudioRecorder|CBCentralManager|CBPeripheralManager|CABTMIDI\w+|CLLocationManager|PHPhotoLibrary|CNContactStore|ASIdentifierManager)"
for who, folder in BOTH:
    program = f"{folder}/Riemann Synth"
    archs = run("lipo", "-archs", program).split()
    check(f"{who} is for devices' chips only", archs == ["arm64"], " ".join(archs))
    made = run("vtool", "-show-build", program)
    check(f"{who} is no simulator's program", re.findall(r"platform (\S+)", made) == ["IOS"], ", ".join(re.findall(r"(?:platform|minos|sdk) \S+", made)))
    words = [s.strip() for s in run("strings", "-", program).split("\n")]
    used = run("nm", "-u", program).split() + words
    calls = {kind: sorted({s for s in used if re.search(rule, s)}) for kind, rule in REASON.items()}
    has = {kind for kind, names in calls.items() if names}
    declared = plist(f"{folder}/PrivacyInfo.xcprivacy")
    says = {a["NSPrivacyAccessedAPIType"].replace("NSPrivacyAccessedAPICategory", "") for a in declared["NSPrivacyAccessedAPITypes"]}
    check(f"{who} declares the calls that need a reason, those and no others", has == says, "; ".join(f"{kind}: {' '.join(names)}" for kind, names in calls.items() if names) + f"; declared: {', '.join(sorted(says))}")
    data = [d["NSPrivacyCollectedDataType"].replace("NSPrivacyCollectedDataType", "") for d in declared["NSPrivacyCollectedDataTypes"]]
    check(f"{who} declares what it passes on", data == (["DeviceID"] if folder == APP else []), ", ".join(data) or "nothing")
    touchy = sorted({m[0] for s in used if (m := re.search(PRIVATE, s))})
    check(f"{who} contains no call Apple wants a purpose text for", not touchy, ", ".join(touchy) or "none")
    extra = [f for f in os.listdir(folder) if f.endswith((".a", ".dylib", ".framework", ".o")) or f == "Frameworks"]
    check(f"{who} brings no libraries along", not extra, ", ".join(extra) or "none")
    # the licences: what its parts ask for, and not the desktop's, which put the whole under the GPL and the AGPL
    with open(f"{folder}/Licences.txt", encoding="utf-8") as f:
        text = f.read()
    asked = ("Copyright 2022 The Bricolage Grotesque Project Authors", "Copyright 2022 The Figtree Project Authors", "SIL OPEN FONT LICENSE Version 1.1", "Behdad Esfahbod", "Apache License", "This software is based in part on the work of the Independent JPEG Group")
    check(f"{who} carries the licences of its parts", all(a in text for a in asked) and "@" not in text, ", ".join(a for a in asked if a not in text) or f"{len(text)} letters")
    check(f"{who} is not passed on under the desktop's", not {"LICENSE", "THIRD_PARTY_NOTICES.md", "licenses"} & set(os.listdir(folder)) and "GNU" not in text)
    if folder == APP:
        whose = sorted({s for s in words if s in ("push:production", "push:sandbox")})  # App.mm
        check("its device tokens are Apple's production ones", whose == ["push:production"], ", ".join(whose))

# ---------- its signature: what it may do ----------
for who, folder in BOTH:
    may = plistlib.loads(subprocess.run(["codesign", "-d", "--entitlements", "-", "--xml", folder], capture_output=True).stdout or plistlib.dumps({}))
    if folder == APP:
        check("the app may be sent notifications", may.get("aps-environment") == ("production" if STORE else "development"), may.get("aps-environment"))
    else:
        check("the plugin may do nothing of the kind", "aps-environment" not in may)
    if STORE:
        check(f"{who} is signed", subprocess.run(["codesign", "--verify", "--strict", folder]).returncode == 0)
        check(f"{who} can't be debugged", not may.get("get-task-allow"))

print(f"{len(wrong)} wrong" if wrong else "nothing Apple would refuse, as far as this looks")
sys.exit(bool(wrong))
