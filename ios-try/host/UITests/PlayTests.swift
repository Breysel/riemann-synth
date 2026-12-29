// Drives the test host as a person would: taps Play on the plugin's face and reads the host's level meter before and
// after, and on an iPad turns the device sideways for the plugin strip and the whole screen. Pictures and notes go to
// RIEMANN_OUT (a folder on the Mac running the simulator).
import XCTest

final class PlayTests: XCTestCase {
    let out = URL(fileURLWithPath: ProcessInfo.processInfo.environment["RIEMANN_OUT"] ?? NSTemporaryDirectory())
    let device = UIDevice.current.userInterfaceIdiom == .pad ? "ipad" : "iphone"

    override func setUp() {
        continueAfterFailure = true
        XCUIDevice.shared.orientation = .portrait
    }

    override func tearDown() { XCUIDevice.shared.orientation = .portrait }

    func save(_ name: String) {
        let shot = XCUIScreen.main.screenshot()
        try? shot.pngRepresentation.write(to: out.appendingPathComponent("\(device)-\(name).png"))
        let a = XCTAttachment(screenshot: shot)
        a.name = name
        a.lifetime = .keepAlways
        add(a)
    }

    func note(_ name: String, _ text: String) {
        try? text.write(to: out.appendingPathComponent("\(device)-\(name).txt"), atomically: true, encoding: .utf8)
    }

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
        let play = labelled(app.switches, "play")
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

    func test2Sideways() throws {
        guard device == "ipad" else { throw XCTSkip("iPad only") }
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
}
