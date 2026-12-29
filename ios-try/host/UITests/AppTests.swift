// The app of its own, driven as a person would: the synth on the whole screen, two fingers on it, turned, left and come
// back to; and news by notification, Mika's question, the system's, every answer to them and what brumm.club hears of each.
// brumm.club is a stand-in on the Mac (ios-try/club.py): its notes, the answers it is to give and the system log are
// files in RIEMANN_OUT. ios-try/run.sh runs each test on a device that never saw the app.
import XCTest

final class AppTests: XCTestCase {
    let app = XCUIApplication(bundleIdentifier: "club.brumm.riemann-synth")
    let home = XCUIApplication(bundleIdentifier: "com.apple.springboard")
    let token = String(repeating: "a1", count: 32), other = String(repeating: "b2", count: 32)

    override func setUp() {
        continueAfterFailure = name.contains("testSynth") // its steps stand alone, those of the others build on each other
        XCUIDevice.shared.orientation = .portrait
        answer(204)
        before = heard().count
        turnedDown = refused()
    }

    override func tearDown() {
        save("app-\(name.filter(\.isLetter).suffix(11))-end")
        app.terminate()
        XCUIDevice.shared.orientation = .portrait
    }

    // ---------- what brumm.club hears ----------
    /** what the stand-in answers to a token from now on */
    func answer(_ code: Int) { try? "\(code)".write(to: out.appendingPathComponent("club-answer"), atomically: false, encoding: .utf8) }

    /** what it heard about tokens, each as "POST a1a1… sandbox 204"; anything sent along that shouldn't be fails here */
    func heard() -> [String] {
        read("club.txt").compactMap { line in
            guard let all = try? JSONSerialization.jsonObject(with: Data(line.utf8)) as? [Any], all.count == 5,
                  let method = all[0] as? String, let path = all[1] as? String, let code = all[2] as? Int,
                  let headers = all[3] as? [String: String], let text = all[4] as? String, path == "/plugin/push" else { return nil }
            let body = (try? JSONSerialization.jsonObject(with: Data(text.utf8))) as? [String: String] ?? [:]
            XCTAssertEqual(Set(body.keys), ["app", "token", "env"])
            XCTAssertEqual(body["app"], "riemann-synth")
            let sent = headers.filter { !["host", "content-length", "connection", "accept", "accept-encoding", "priority"].contains($0.key.lowercased()) }
            XCTAssertEqual(sent, ["Content-Type": "application/json", "User-Agent": "Riemann Synth", "Accept-Language": "*"], "sent along")
            return "\(method) \(body["token"] ?? "?") \(body["env"] ?? "?") \(code)"
        }
    }

    /** it has heard exactly this since `before`, and hears nothing more for a while. A cloud simulator now and then takes
        20 s to look at the stand-in's certificate and then turns it down: a try that failed, so the app tries again at its
        next start, which it gets here. */
    func expect(_ all: [String], _ why: String) {
        for _ in 0 ..< 3 {
            for _ in 0 ..< 30 where heard().count - before < all.count { sleep(1) }
            if heard().count - before >= all.count || refused() == turnedDown { break }
            turnedDown = refused()
            note("app-again", "started again for \"\(why)\": the stand-in's certificate was turned down\n")
            start(token: launched)
        }
        sleep(4)
        turnedDown = refused()
        XCTAssertEqual(Array(heard().dropFirst(before)), all, why)
    }
    var before = 0, turnedDown = 0, launched = ""
    func refused() -> Int { read("club.err").filter { $0.hasPrefix("Exception occurred") }.count }

    // ---------- the app, Mika and the system's question ----------
    func start(token: String) {
        launched = token
        app.terminate()
        app.launchEnvironment = ["RIEMANN_PUSH_TOKEN": token] // Apple gives a cloud Mac's simulator none
        app.launch()
        XCTAssert(mika.waitForExistence(timeout: 90), "the face never came up")
        sleep(3)
    }

    var mika: XCUIElement { app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Write to Daniel, brumm.club, notifications'")).firstMatch }
    var question: XCUIElement { home.alerts.firstMatch }
    func noQuestion(_ why: String) { XCTAssertFalse(question.waitForExistence(timeout: 6), why) }

    /** Mika, tapped if he isn't talking yet, says this about notifications */
    func says(_ words: String, _ why: String) {
        if !app.buttons["Licences"].exists { mika.tap() }
        let line = app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", words)).firstMatch
        XCTAssert(line.waitForExistence(timeout: 20), "\(why): Mika should say \(words)")
    }
    static let ask = "Want to hear when there is a new version", on = "Notifications: on.", off = "Notifications: off.", blocked = "Notifications are off in the"

    // ---------- the synth ----------
    /** the last levels the app wrote to the system log, twice a second, in dB */
    func levels(_ n: Int) -> [Double] {
        read("\(device)-trace.txt").suffix(400).filter { $0.contains("RIEMANN-APP level ") }.suffix(n)
            .compactMap { Double($0.components(separatedBy: "RIEMANN-APP level ")[1].components(separatedBy: " dB")[0]) }
    }

    /** how fast the sound has run lately, with Play on: 1 is right (48 ticks a bar at 124 bpm) */
    func speed() -> Double {
        var seen: [(at: Double, tick: Double)] = []
        for line in read("\(device)-trace.txt").suffix(200) {
            guard let mark = line.range(of: "RIEMANN-AUV3 tick "), let tick = Double(line[mark.upperBound...].trimmingCharacters(in: .whitespaces)) else { continue }
            let clock: [Double] = line.dropFirst(11).prefix(12).split(separator: ":").compactMap { Double($0) }
            if clock.count == 3 { seen.append((clock[0] * 3600 + clock[1] * 60 + clock[2], tick)) }
        }
        let last = seen.suffix(5)
        guard let from = last.first, let to = last.last, to.at > from.at else { return 0 }
        return (to.tick - from.tick) / (to.at - from.at) / 24.8
    }

    func loud(_ why: String) {
        sleep(3)
        let now = levels(4)
        XCTAssertGreaterThan(now.max() ?? -120, -40, "\(why): \(now)")
    }

    func testSynth() {
        app.launch()
        let play = playButton(app)
        XCTAssert(play.waitForExistence(timeout: 90), "no Play on the face")
        noQuestion("the app asks nothing by itself")
        XCTAssertLessThan(levels(4).max() ?? 0, -90, "silent before a key")
        save("app-upright")
        for name in ["Groove", "Zeros", "Envelope", "Space", "Keys"] where tab(app, name).exists {
            tab(app, name).tap()
            sleep(1)
            save("app-tab-\(name.lowercased())")
        }

        twoFingers(app, "app")
        loud("Play")
        for (turn, name) in [(UIDeviceOrientation.landscapeLeft, "app-sideways"), (.portraitUpsideDown, "app-upside-down"), (.landscapeRight, "app-sideways-right"), (.portrait, "app-upright-again")] {
            XCUIDevice.shared.orientation = turn
            loud("turned, \(name)")
            save(name)
            let wide = app.windows.firstMatch.frame
            if turn.isLandscape { XCTAssertGreaterThan(wide.width, wide.height, name) }
            if turn == .portrait { XCTAssertLessThan(wide.width, wide.height, name) }
        }
        let before = speed()
        XCUIDevice.shared.press(.home)
        sleep(5)
        save("home")
        app.activate()
        loud("back from the home screen")
        sleep(3)
        note("app-speed", String(format: "the sound's speed before leaving the app %.2f, after coming back %.2f (1 is right)\n", before, speed()))
        save("app-back")

        play.tap() // off; once it is quiet Mika asks by himself, and only he
        XCTAssert(app.buttons["Yes, tell me"].waitForExistence(timeout: 60), "Mika asks after something was played")
        noQuestion("the system asks only after his yes")
        save("app-mika-asks")
    }

    // ---------- news by notification ----------
    func testYes() {
        answer(500)
        start(token: token)
        noQuestion("before the player said yes in the window")
        says(Self.ask, "the first start")
        save("app-ask")
        app.buttons["Yes, tell me"].tap()
        XCTAssert(question.waitForExistence(timeout: 20), "the system's question")
        save("question")
        expect([], "nothing is sent before the answer")
        question.buttons["Allow"].tap()
        says(Self.on, "allowed")
        save("app-on")
        expect(["POST \(token) sandbox 500"], "the token, once")
        XCTAssertFalse(app.alerts.firstMatch.exists, "a failure is silent")

        answer(204)
        start(token: token)
        says(Self.on, "the second start")
        noQuestion("asked once")
        expect(["POST \(token) sandbox 500", "POST \(token) sandbox 204"], "again, as the first try failed")
        start(token: token)
        says(Self.on, "the third start")
        expect(["POST \(token) sandbox 500", "POST \(token) sandbox 204"], "nothing new, nothing sent")

        before = heard().count
        start(token: other)
        expect(["POST \(other) sandbox 204"], "a new token")
        answer(500)
        says(Self.on, "with a new token")
        app.buttons["Turn off"].tap()
        says(Self.off, "switched off in the window")
        expect(["POST \(other) sandbox 204", "DELETE \(other) sandbox 500"], "taken back at once")
        answer(204)
        start(token: other)
        says(Self.off, "the next start")
        expect(["POST \(other) sandbox 204", "DELETE \(other) sandbox 500", "DELETE \(other) sandbox 204"], "again, as the first try failed")
        start(token: other)
        says(Self.off, "the start after")
        expect(["POST \(other) sandbox 204", "DELETE \(other) sandbox 500", "DELETE \(other) sandbox 204"], "nothing left to take back")
        before = heard().count
        app.buttons["Turn on"].tap()
        says(Self.on, "on again")
        noQuestion("the system asks only once")
        expect(["POST \(other) sandbox 204"], "on again")

        notification(url: "https://brumm.club/learn/riemann-synth", opens: true)
        notification(url: "https://example.com/", opens: false)

        before = heard().count
        settings(on: false)
        start(token: other)
        says(Self.blocked, "switched off in the device's settings")
        save("app-blocked")
        expect(["DELETE \(other) sandbox 204"], "taken back at the next start")
        settings(on: true)
        start(token: other)
        says(Self.on, "switched on in the device's settings")
        expect(["DELETE \(other) sandbox 204", "POST \(other) sandbox 204"], "and sent again")
        says(Self.on, "still")
        app.buttons["Licences"].tap()
        let text = app.textViews.firstMatch
        XCTAssert(text.waitForExistence(timeout: 10), "the licences")
        XCTAssert((text.value as? String ?? "").contains("Open Font License"))
        sleep(1)
        save("app-licences")
        app.buttons["Done"].tap()
        XCTAssert(text.waitForNonExistence(timeout: 10), "Done closes them")
    }

    func testBlocked() {
        start(token: token)
        says(Self.ask, "the first start")
        app.buttons["No thanks"].tap()
        noQuestion("a no needs no system's question")
        says(Self.off, "no in the window")
        start(token: token)
        says(Self.off, "the next start")
        app.buttons["Turn on"].tap()
        XCTAssert(question.waitForExistence(timeout: 20), "the system's question")
        question.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Don'")).firstMatch.tap()
        says(Self.blocked, "yes in the window, no to the system")
        start(token: token)
        says(Self.blocked, "the next start")
        noQuestion("never asked again")
        expect([], "on a no nothing is sent")
    }

    /** a notification comes while the synth is away; a tap on it opens its page, if it is one of ours */
    func notification(url: String, opens: Bool) {
        let safari = XCUIApplication(bundleIdentifier: "com.apple.mobilesafari"), words = "A test for \(url)"
        safari.terminate()
        XCUIDevice.shared.press(.home)
        sleep(2)
        try? "{\"aps\":{\"alert\":{\"title\":\"Riemann Synth\",\"body\":\"\(words)\"}},\"url\":\"\(url)\"}".write(to: out.appendingPathComponent("notify.json"), atomically: true, encoding: .utf8) // run.sh sends it
        let banner = home.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", words)).firstMatch
        XCTAssert(banner.waitForExistence(timeout: 30), "the notification")
        save("notification")
        banner.tap()
        if opens {
            XCTAssert(safari.wait(for: .runningForeground, timeout: 30), "the browser opens")
            let page = "\"\(url.replacingOccurrences(of: "https://brumm.club", with: ""))\""
            for _ in 0 ..< 60 where !read("club.txt").contains(where: { $0.contains(page) }) { sleep(1) }
            XCTAssertEqual(read("club.txt").filter { $0.contains(page) }.count, 1, "the page, once")
            save("notification-page")
        } else {
            XCTAssert(app.wait(for: .runningForeground, timeout: 30), "the app opens")
            sleep(6)
            XCTAssertEqual(app.state, .runningForeground, "and stays: no address but ours")
        }
        app.activate()
    }

    /** the device's own switch: Settings, Apps, Riemann Synth, Notifications */
    func settings(on: Bool) {
        let settings = XCUIApplication(bundleIdentifier: "com.apple.Preferences")
        settings.terminate()
        settings.launch()
        for place in ["Apps", "Riemann Synth", "Notifications"] {
            let row = settings.descendants(matching: .any).matching(NSPredicate(format: "label == %@ AND (elementType == %d OR elementType == %d OR elementType == %d)", place, XCUIElement.ElementType.cell.rawValue, XCUIElement.ElementType.button.rawValue, XCUIElement.ElementType.staticText.rawValue)).firstMatch
            for _ in 0 ..< 8 where !(row.waitForExistence(timeout: 3) && row.isHittable) { settings.swipeUp() }
            row.tap()
            sleep(2)
            save("settings-\(place.filter(\.isLetter).lowercased())")
        }
        let allow = settings.switches.matching(NSPredicate(format: "label CONTAINS[c] 'Allow Notifications'")).firstMatch
        XCTAssert(allow.waitForExistence(timeout: 10), "the switch in the settings")
        let want = on ? "1" : "0"
        if allow.value as? String != want { allow.tap() }
        sleep(1)
        if allow.value as? String != want { allow.coordinate(withNormalizedOffset: CGVector(dx: 0.93, dy: 0.5)).tap() } // where the switch itself is in its row
        sleep(1)
        XCTAssertEqual(allow.value as? String, want, "the switch in the settings")
        settings.terminate()
    }
}
