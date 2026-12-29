// Drives the test host as a person would: taps Play on the plugin's face and reads the host's level meter before and
// after, turns the device sideways for the plugin strip and the whole screen, and plays it with two fingers. Pictures and
// notes go to RIEMANN_OUT (a folder on the Mac running the simulator).
import XCTest

final class PlayTests: XCTestCase {
    override func setUp() {
        continueAfterFailure = true
        XCUIDevice.shared.orientation = .portrait
    }

    override func tearDown() { XCUIDevice.shared.orientation = .portrait }

    /** the host, started with these arguments, once it shows the plugin's view */
    func launch(_ args: [String]) -> XCUIApplication {
        let app = XCUIApplication()
        app.launchArguments = args
        app.launch()
        let status = app.staticTexts.matching(identifier: "status").firstMatch
        wait(for: [expectation(for: NSPredicate(format: "label == %@", "plugin view added"), evaluatedWith: status)], timeout: 120)
        return app
    }

    func labelled(_ query: XCUIElementQuery, _ text: String) -> XCUIElement {
        query.matching(NSPredicate(format: "label ==[c] %@", text)).firstMatch
    }

    func test1TapPlay() throws {
        let app = launch(["-layout", "full"])
        sleep(12) // the face is up, the hall is made, the host's own test note has died away
        let meter = app.staticTexts.matching(identifier: "level").firstMatch
        let before = meter.label
        let face = labelled(app.otherElements, "Riemann synth").waitForExistence(timeout: 30)
        save("tap-before")

        var how = "found by its label, as a person using VoiceOver would"
        let play = playButton(app)
        var wasOn = "?"
        if play.waitForExistence(timeout: 30) {
            wasOn = String(describing: play.value ?? "")
            play.tap()
        } else {
            how = "not found by accessibility"
            note("tree", app.debugDescription)
            if let at = ProcessInfo.processInfo.environment["RIEMANN_PLAY_AT"]?.split(separator: ","), at.count == 2,
               let x = Double(at[0]), let y = Double(at[1]) {
                app.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: x, dy: y)).tap()
                how += ", tapped at \(x),\(y)"
            }
        }
        var levels: [String] = []
        for _ in 0 ..< 8 {
            sleep(1)
            levels.append(meter.label)
        }
        let isOn = play.exists ? String(describing: play.value ?? "") : "?"
        save("tap-after")
        note("play", """
            the face seen by accessibility: \(face)
            Play: \(how); its switch before \(wasOn), after \(isOn)
            meter before the tap: \(before)
            meter each second after: \(levels.joined(separator: " | "))

            """)
        let heard = levels.compactMap { Double($0.components(separatedBy: " ").dropFirst().first ?? "") }.max() ?? -120
        XCTAssertGreaterThan(heard, -40, "no sound after a tap on Play")
    }

    func test2Sideways() {
        XCUIDevice.shared.orientation = .landscapeLeft
        sleep(2)
        var app = launch(["-layout", "strip"])
        sleep(10)
        save("strip-landscape")
        app.terminate()
        app = launch(["-layout", "full"])
        sleep(10)
        save("full-landscape")
        app.terminate()
    }

    /** a key held and Play tapped in the plugin's window; then Mika there: how to write to Daniel, no news, no question */
    func test3Fingers() {
        let app = launch(["-layout", "full"])
        sleep(12)
        twoFingers(app, "host")
        let mika = app.buttons["Write to Daniel, and the version"]
        XCTAssert(mika.waitForExistence(timeout: 10), "Mika in a host")
        mika.tap()
        sleep(1)
        save("host-mika")
        for not in ["Yes, tell me", "brumm.club", "Licences", "Turn on"] { XCTAssertFalse(app.buttons[not].exists, "\(not) has no place in a host") }
        app.buttons["Write to Daniel"].tap()
        let shown = app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS 'https://brumm.club/learn/riemann-synth'")).firstMatch
        XCTAssert(shown.waitForExistence(timeout: 10), "iOS lets a plugin open no page, so it shows the address")
        XCTAssertFalse(app.descendants(matching: .any).matching(NSPredicate(format: "label == 'Presets'")).firstMatch.exists, "the tap went on to what lay under Mika's words")
        save("host-address")
    }
}
