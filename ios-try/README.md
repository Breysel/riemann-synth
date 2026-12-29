# The Riemann Synth on iPad and iPhone

Built from `main`; the branch `ios-auv3-try` is where it is tried (a push there runs the simulators). One app: opened by itself it is the synth, full screen; and it
brings the plugin (AUv3) that GarageBand, Logic, AUM and other hosts on the device load. iOS 16 and up.

- `CMakeLists.txt`, iOS only: JUCE's Standalone (the app) with the AUv3 inside it, their facts for Apple, and the
  licence JUCE is used under there (its free EULA, not the AGPL: the app must not be passed on under the GPL).
- `plugin/ios/`: the app (`App.mm`), the icon (`icon.html` is the drawing, `node scripts/ios-icon.mjs` renders it), the
  launch screen, the licences shown in the window, and what Apple wants declared (`*.xcprivacy`).
- `plugin/src/Editor.cpp`, iOS only: the window takes whatever size the host gives, stays loaded while a host hides it,
  and never lets the page ask brumm.club for news (Apple allows a plugin none).
- **The face** is laid out for fingers in whatever room it gets (`web/riemann-synth.js`, `fitIOS`; CLAUDE.md).
- **News by notification,** the app only: the window has the question and the switch, the app does the rest
  (`plugin/ios/Ios.h`). Only a yes there brings the system's question. On yes the device's token goes to
  `https://brumm.club/plugin/push` (`POST`, JSON `app`, `token`, `env`), again only when it changed or the last try
  failed; on a no, there or in the device's settings, `DELETE` with the same body. No sound, no badge. `env` is a build
  flag: `production` for what `archive.sh` makes, else `sandbox`.
- iOS lets a plugin inside a host open no page: there a link shows its address, to copy.

## What GitHub runs

- `ios-try.yml`, on every push to the branch, no secrets. *device*: archives for real devices, unsigned (`archive.sh`),
  and checks what Apple refuses an upload for (`check_app.py`). *ios*: an iPad and an iPhone simulator (`run.sh`): the
  plugin in a small host (`host/`), sound after a tap on Play, the app turned and left, the question asked once, every
  answer to it. brumm.club is a stand-in there (`club.sh`, `club.py`): nothing in a check reaches the real one. Pictures are in
  the run's artifact. `[desktop]` in the commit message also builds Linux, Mac and Windows.
- `ios-release.yml`, by hand: the same archive, signed in Apple's cloud and sent to TestFlight. Its build number is its
  own run number. `asc.py` registers the ids and the notifications by itself (`python3 tests/ios_asc.py` tests it).
  GitHub only offers a workflow by hand once its file is on `main`.

Macs are scarce at GitHub, so the jobs run one after another. "The job was not acquired by Runner" means none was free:
run it again, nothing is wrong.

## What only a real device or Apple can show

The sound by ear and its delay under a finger, memory in a real host (in the simulator the plugin with its window takes
about 110 MB), a real token from Apple, the signing and the upload (they need the keys below). **Listen first whether the
app's sound ever drags:** in the cloud's simulators the app (never the plugin in the host) now and then falls to a 30th of
its speed, for as long as 79 s, at any moment. The Mac's sound system then logs "skipping cycle due to overload" every
1.3 s (in 24 of 117 starts of the app, 29 Dec, also with nothing playing). Leaving the app and coming back ended the one it
met. It is
not the synth being slow: while it dragged, making the sound took 1% of a buffer's time with nothing playing and 22% with
Play on, never more than 40% (`load` in `*-trace.txt`; two drags on an iPhone, 29 Dec). The simulator's sound system asks
too seldom. It also once hung by itself for 10 s at a start and ended the app ("RPC timeout. Apparently deadlocked. Aborting
now" in `*-problems.txt`; the test then says "the face never came up": run it again). Whether a device ever does either is
not known. No test fails for it: `*-app-speed.txt` in the artifact shows
the speed. Known and left as it is:
the app falls silent when it is left and goes on when it is back, it keeps the screen awake, and it opens with the
first preset once iOS has ended it.

## To TestFlight: what Daniel clicks

Once:

1. [App Store Connect](https://appstoreconnect.apple.com) → Users and Access → Integrations → App Store Connect API.
   The first time: Request Access, tick, Submit.
2. There: Generate API Key. Name `GitHub`, access **Admin**, Generate. (With less, Apple signs nothing; with it, the app's
   ids, its notifications, certificates and profiles need no clicks.)
3. There: Download, next to the new key. It works only once.
4. GitHub → riemann-synth → Settings → Secrets and variables → Actions → New repository secret, three times:
   `ASC_KEY_ID` (the key's ID, in its row), `ASC_ISSUER_ID` (above the list), `ASC_KEY_P8` (the file's whole text; it opens
   in TextEdit). `APPLE_TEAM_ID` is there already.
5. GitHub → Actions → ios-release → Run workflow → Run workflow. It registers the ids and stops: the app is missing.
6. App Store Connect → Apps → **+** → New App: iOS, `Riemann Synth`, English, the bundle ID `club.brumm.riemann-synth`
   from the list, SKU `riemann-synth`, Full Access → Create.
7. That app → TestFlight → **+** next to Internal Testing → a name, Enable automatic distribution ticked → Create.
8. In that group: Invite Testers → tick himself → Add.
9. On the iPad: the TestFlight app from the App Store, the same Apple ID.

Every time: step 5. The build is in TestFlight some minutes later.

For sending news, not needed for TestFlight (the server's side, `docs/specs/2026-12-29-ios-push.md` in Brumm's repo):

10. [developer.apple.com/account](https://developer.apple.com/account) → Certificates, IDs & Profiles → Keys → **+** →
    name `brumm news`, tick Apple Push Notifications service (APNs) → Configure: Sandbox & Production, Team Scoped → Save →
    Continue → Register.
11. Download the key (only once), and put it with its ID and the team's into the server's settings (Render), as the spec says.
