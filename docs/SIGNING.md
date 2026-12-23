# Signing and notarising the Mac build

Status: live since 1 Dec 2026. The five secrets exist, and every build signs with the Developer ID (team BX276TC6TT), notarises the installer and staples the ticket. Build 24 was the first: Apple accepted it, Gatekeeper accepts it for install, and on Daniel's Mac it opened with no "Open Anyway" and played in Ableton as VST3 and AU. The certificates were made on the website (developer.apple.com → Certificates → **+**, uploading a request file), not in Xcode as step 1 says: Xcode refused with "only the account holder" although Daniel, enrolled as an Individual, is the Account Holder. The pair in use was made from keys created outside any keychain; it expires on 31 Dec 2027.

Windows is not signed in the beta (a certificate is a separate purchase): SmartScreen warns about an unknown publisher (More info → Run anyway), and on a Windows 11 PC with Smart App Control switched on the installer may be blocked outright.

## What Daniel does, once (about 15 minutes, on his Mac)

1. **Two certificates.** Xcode → Settings → Accounts → his Apple ID → Manage Certificates → **+** → "Developer ID Application", then **+** again → "Developer ID Installer". (Only the Account Holder can make these.) They come from Apple's G2 authority and must be renewed every year (Apple, 1 Oct 2026); then repeat steps 2 and 5.
2. **Export both as one file.** Keychain Access (Spotlight finds it) → login → My Certificates → select both "Developer ID …" lines (each with its key under it) → right click → Export 2 items → `certs.p12`, with a password he makes up.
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

GitHub never shows a secret again once it is saved. But anyone, person or agent, who can push to this repository can write a build step that uses or sends the secrets, so keep write access small.

## What the build then does (`.github/workflows/build.yml`, job `mac`)

- builds, tests, and runs pluginval and Apple's `auval` first, on an ad hoc signature: no downloaded tool runs once a certificate is on the machine, and only the signing and notarising steps are given the secrets,
- makes a keychain for this one run and imports the two certificates (it stops with a plain message if one of the five secrets or one of the two certificates is missing),
- signs the VST3 and the AU with "Developer ID Application", hardened runtime, timestamp, and runs `auval` once more on the signed AU,
- builds the installer signed with "Developer ID Installer",
- sends it to Apple's notary and waits up to 30 minutes. Accepted: it staples the ticket and asks Gatekeeper (`spctl`) whether it would open it. Refused: it prints Apple's log and fails. No answer yet: it ships the signed installer without the stapled ticket and says so; once Apple accepts, macOS finds the ticket online. The run's summary and the release notes say which of the three it was.

## If it fails

- *"no identity found"*: the .p12 holds a certificate without its private key. Export again from **My Certificates** with the key lines included.
- *notary "Invalid"*: the run prints the submission id; `xcrun notarytool log <id>` with the same `--apple-id`, `--team-id` and `--password` names the file and the reason.
- *the job stops at "Notarise" after 90 minutes*: Apple sometimes holds a new team's first submissions for hours or longer. `xcrun notarytool history` (with the same three credentials) shows them. Once Apple has accepted a team's first submissions, later ones usually take minutes; then run the build again.
- *"never reached Apple's notary"*: the login or the network, not the plugin. The app-specific password may have been revoked (a new Apple ID password does that): make a new one and put it into `APPLE_APP_PASSWORD`. Nothing is published until it works.
- *"agreement"* errors: a new licence agreement waits at developer.apple.com; accept it and run again.
