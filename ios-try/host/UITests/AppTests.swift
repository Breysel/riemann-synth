// The app of its own, driven as a person would: the synth on the whole screen, turned, left and come back to; and news by
// notification, its question, its yes, its no and what brumm.club hears of each. brumm.club is a stand-in on the Mac
// (ios-try/club.py): its notes, the answers it is to give and the system log are files in RIEMANN_OUT.
//
// The page's own question and switch are not needed for this: a script puts plain buttons for the same messages into it.
// ios-try/run.sh runs each test on a device that never saw the app, or testBlocked would find the question answered.
import XCTest

final class AppTests: XCTestCase {
    let out = URL(fileURLWithPath: ProcessInfo.processInfo.environment["RIEMANN_OUT"] ?? NSTemporaryDirectory())
    let device = UIDevice.current.userInterfaceIdiom == .pad ? "ipad" : "iphone"
    let app = XCUIApplication(bundleIdentifier: "club.brumm.riemann-synth")
    let home = XCUIApplication(bundleIdentifier: "com.apple.springboard")

    override func setUp() {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        answer(204)
    }

    override func tearDown() {
        save("app-\(name.filter(\.isLetter).suffix(24))-end")
        app.terminate()
        XCUIDevice.shared.orientation = .portrait
    }

    // ---------- what the test sees and does ----------
    func save(_ name: String) {
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: out.appendingPathComponent("\(device)-\(name).png"))
    }

    func read(_ file: String) -> [Substring] {
        ((try? String(contentsOf: out.appendingPathComponent(file), encoding: .utf8)) ?? "").split(separator: "\n")
    }

    /** what the stand-in answers to a token from now on */
    func answer(_ code: Int) { try? "\(code)".write(to: out.appendingPathComponent("club-answer"), atomically: false, encoding: .utf8) }

    /** what brumm.club heard about tokens, each as "POST aa11… production 204"; anything sent along that shouldn't be fails here */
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

    /** brumm.club has heard exactly this since the test began, and hears nothing more for a while */
    func expect(_ all: [String], _ why: String) {
        for _ in 0 ..< 20 where heard().count - before < all.count { sleep(1) }
        sleep(4)
        XCTAssertEqual(Array(heard().dropFirst(before)), all, why)
    }
    var before = 0

    static let buttons = """
        (() => {
          const rs = window.__JUCE__.backend, box = document.createElement("div"), said = document.createElement("span");
          box.style.cssText = "position:fixed;left:0;right:0;bottom:30%;z-index:99999;background:#fff;color:#000;font:16px sans-serif;display:flex;gap:16px;padding:8px";
          for (const [name, m] of [["Test yes", { t: "push", on: true }], ["Test no", { t: "push", on: false }], ["Test licences", { t: "licences" }]]) {
            const b = document.createElement("button"); b.textContent = name; b.onclick = () => rs.emitEvent("rs", m); box.append(b);
          }
          let app = "?";
          rs.addEventListener("rs", (m) => { if (m.t === "state") app = m.app; if (m.t === "state" || m.t === "push") said.textContent = `app ${app}, push ${m.push}`; });
          box.append(said); document.body.append(box);
          rs.emitEvent("rs", { t: "hello" });
        })();
        """

    /** the app started, with the test's buttons in its page and this as the token Apple would give the device */
    func start(token: String) {
        app.terminate()
        app.launchEnvironment = ["RIEMANN_PUSH_TOKEN": token, "RIEMANN_TEST_PAGE": Self.buttons]
        app.launch()
        XCTAssert(app.buttons["Test yes"].waitForExistence(timeout: 90), "the page never came up")
    }

    func says(_ push: String, _ why: String) {
        let text = app.staticTexts["app true, push \(push)"]
        if !text.waitForExistence(timeout: 20) {
            let all = app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'push '")).allElementsBoundByIndex.map(\.label)
            XCTFail("\(why): the page should hear \(push), it says \(all)")
        }
    }

    var question: XCUIElement { home.alerts.firstMatch }
    func noQuestion(_ why: String) { XCTAssertFalse(question.waitForExistence(timeout: 6), why) }

    // ---------- the synth ----------
    /** the last levels the app wrote to the system log, twice a second, in dB */
    func levels(_ n: Int) -> [Double] {
        read("\(device)-trace.txt").suffix(400).filter { $0.contains("RIEMANN-APP level ") }.suffix(n)
            .compactMap { Double($0.components(separatedBy: "RIEMANN-APP level ")[1].components(separatedBy: " dB")[0]) }
    }

    func loud(_ why: String) {
        sleep(3)
        let now = levels(4)
        XCTAssertGreaterThan(now.max() ?? -120, -40, "\(why): \(now)")
    }

    func testSynth() {
        app.launch()
        let play = app.switches.matching(NSPredicate(format: "label ==[c] 'play'")).firstMatch
        XCTAssert(play.waitForExistence(timeout: 90), "no Play on the face")
        noQuestion("the app asks nothing by itself")
        save("app-upright")
        XCTAssertLessThan(levels(4).max() ?? 0, -90, "silent before Play")
        play.tap()
        loud("Play")
        for (turn, name) in [(UIDeviceOrientation.landscapeLeft, "app-sideways"), (.portraitUpsideDown, "app-upside-down"), (.landscapeRight, "app-sideways-right"), (.portrait, "app-upright-again")] {
            XCUIDevice.shared.orientation = turn
            loud("turned, \(name)")
            save(name)
            let wide = app.windows.firstMatch.frame
            if turn.isLandscape { XCTAssertGreaterThan(wide.width, wide.height, name) }
            if turn == .portrait { XCTAssertLessThan(wide.width, wide.height, name) }
        }
        XCUIDevice.shared.press(.home)
        sleep(5)
        save("home")
        app.activate()
        loud("back from the home screen")
        save("app-back")
    }

    // ---------- news by notification ----------
    func testYes() {
        let a = String(repeating: "a1", count: 32), b = String(repeating: "b2", count: 32)
        before = heard().count

        answer(500)
        start(token: a)
        says("ask", "the first start")
        noQuestion("before the player said yes in the window")
        save("app-ask")
        app.buttons["Test yes"].tap()
        XCTAssert(question.waitForExistence(timeout: 20), "the system's question")
        save("question")
        expect([], "nothing is sent before the answer")
        question.buttons["Allow"].tap()
        says("on", "allowed")
        expect(["POST \(a) sandbox 500"], "the token, once")
        XCTAssertFalse(app.alerts.firstMatch.exists, "a failure is silent")

        answer(204)
        start(token: a)
        says("on", "the second start")
        noQuestion("asked once")
        expect(["POST \(a) sandbox 500", "POST \(a) sandbox 204"], "again, as the first try failed")
        start(token: a)
        says("on", "the third start")
        expect(["POST \(a) sandbox 500", "POST \(a) sandbox 204"], "nothing new, nothing sent")

        before = heard().count
        start(token: b)
        expect(["POST \(b) sandbox 204"], "a new token")
        answer(500)
        app.buttons["Test no"].tap()
        says("off", "switched off in the window")
        expect(["POST \(b) sandbox 204", "DELETE \(b) sandbox 500"], "taken back at once")
        answer(204)
        start(token: b)
        says("off", "the next start")
        expect(["POST \(b) sandbox 204", "DELETE \(b) sandbox 500", "DELETE \(b) sandbox 204"], "again, as the first try failed")
        start(token: b)
        says("off", "the start after")
        expect(["POST \(b) sandbox 204", "DELETE \(b) sandbox 500", "DELETE \(b) sandbox 204"], "nothing left to take back")
        before = heard().count
        app.buttons["Test yes"].tap()
        says("on", "on again")
        noQuestion("the system asks only once")
        expect(["POST \(b) sandbox 204"], "on again")

        notification(url: "https://brumm.club/learn/riemann-synth", opens: true)
        notification(url: "https://example.com/", opens: false)

        before = heard().count
        settings(on: false)
        start(token: b)
        says("blocked", "switched off in the device's settings")
        expect(["DELETE \(b) sandbox 204"], "taken back at the next start")
        settings(on: true)
        start(token: b)
        says("on", "switched on in the device's settings")
        expect(["DELETE \(b) sandbox 204", "POST \(b) sandbox 204"], "and sent again")

        app.buttons["Test licences"].tap()
        let text = app.textViews.firstMatch
        XCTAssert(text.waitForExistence(timeout: 10), "the licences")
        XCTAssert((text.value as? String ?? "").contains("Open Font License"))
        sleep(1)
        save("app-licences")
        app.buttons["Done"].tap()
        XCTAssert(text.waitForNonExistence(timeout: 10), "Done closes them")
        nothingAsked()
    }

    func testBlocked() {
        before = heard().count
        start(token: String(repeating: "c3", count: 32))
        says("ask", "the first start")
        app.buttons["Test no"].tap()
        says("off", "no in the window")
        noQuestion("a no needs no system's question")
        start(token: String(repeating: "c3", count: 32))
        says("off", "the next start")
        app.buttons["Test yes"].tap()
        XCTAssert(question.waitForExistence(timeout: 20), "the system's question")
        question.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Don'")).firstMatch.tap()
        says("blocked", "yes in the window, no to the system")
        start(token: String(repeating: "c3", count: 32))
        says("blocked", "the next start")
        noQuestion("never asked again")
        expect([], "on a no nothing is sent")
        nothingAsked()
    }

    /** brumm.club is never asked for news on an iPad or iPhone */
    func nothingAsked() { XCTAssertEqual(read("club.txt").filter { $0.contains("riemann-synth.json") }.count, 0, "asked for news") }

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
            let page = url.replacingOccurrences(of: "https://brumm.club", with: "")
            for _ in 0 ..< 40 where !read("club.txt").contains(where: { $0.contains("\"\(page)\"") }) { sleep(1) }
            XCTAssertEqual(read("club.txt").filter { $0.contains("\"\(page)\"") }.count, 1, "the page, once")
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
        }
        save("settings-\(on ? "on" : "off")")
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
