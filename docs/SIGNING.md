# Signing and notarising the Mac build

Status: built and wired, waiting for the Apple Developer Program approval. Until the five secrets below exist, the cloud build signs ad hoc and says so in its summary; the moment they exist, the next build signs with the Developer ID, notarises the installer and staples the ticket. Nothing in the code changes.

Windows is not signed in the beta (a certificate is a separate purchase): the installer shows SmartScreen's "unknown publisher" once.

## What Daniel does, once (about 15 minutes, on his Mac)

1. **Two certificates.** Xcode → Settings → Accounts → his Apple ID → Manage Certificates → **+** → "Developer ID Application", then **+** again → "Developer ID Installer". (Only the Account Holder can make these.)
2. **Export both as one file.** Keychain Access → login → My Certificates → select both "Developer ID …" lines (each with its key under it) → right click → Export 2 items → `certs.p12`, with a password he makes up.
3. **An app-specific password** for the notary: [account.apple.com](https://account.apple.com) → Sign-In and Security → App-Specific Passwords → **+**, named "notary".
4. **His Team ID:** [developer.apple.com/account](https://developer.apple.com/account) → Membership details (ten letters and digits).
5. **Five secrets** in the repository: GitHub → Breysel/riemann-synth → Settings → Secrets and variables → Actions → New repository secret:

| Name | Value |
| --- | --- |
| `APPLE_CERTS_P12` | the file, as text: `base64 -i certs.p12 \| pbcopy`, then paste |
| `APPLE_CERTS_PASSWORD` | the password from step 2 |
| `APPLE_ID` | the Apple ID's e-mail |
| `APPLE_TEAM_ID` | from step 4 |
| `APPLE_APP_PASSWORD` | from step 3 |

6. **Run the build:** Actions → build → Run workflow. Then delete `certs.p12` from the Mac's Downloads.

A secret can be written but never read back, by anyone, Claude included.

## What the build then does (`.github/workflows/build.yml`, job `mac`)

- makes a keychain for this one run and imports the two certificates,
- signs the VST3 and the AU with "Developer ID Application", hardened runtime, timestamp,
- runs pluginval and Apple's `auval` on the signed plugins,
- builds the installer signed with "Developer ID Installer",
- sends it to Apple's notary, waits for "Accepted", staples the ticket, and asks Gatekeeper (`spctl`) whether it would open it. The answer is in the run's summary.

## If it fails

- *"no identity found"*: the .p12 holds a certificate without its private key. Export again from **My Certificates** with the key lines included.
- *notary "Invalid"*: the run prints the notary's log id; `xcrun notarytool log <id>` names the file and the reason.
- *"agreement"* errors: a new licence agreement waits at developer.apple.com; accept it and run again.
