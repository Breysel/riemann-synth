// Taps Play on the plugin's face inside the test host, the way a finger would, and reads the host's level meter
// before and after. Pictures and a note go to RIEMANN_OUT (a folder on the Mac running the simulator).
import XCTest

final class PlayTests: XCTestCase {
    let out = URL(fileURLWithPath: ProcessInfo.processInfo.environment["RIEMANN_OUT"] ?? NSTemporaryDirectory())
    let device = UIDevice.current.userInterfaceIdiom == .pad ? "ipad" : "iphone"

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

    func testTapPlay() throws {
        continueAfterFailure = true
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication()
        app.launchArguments = ["-layout", "full"]
        app.launch()
        let status = app.staticTexts.matching(identifier: "status").firstMatch
        wait(for: [expectation(for: NSPredicate(format: "label == %@", "plugin view added"), evaluatedWith: status)], timeout: 120)
        sleep(12) // the face loads, the hall is made, the note from the host's own check has died away
        let meter = app.staticTexts.matching(identifier: "level").firstMatch
        let before = meter.label
        save("tap-before")

        var how = "accessibility"
        let play = app.descendants(matching: .any).matching(NSPredicate(format: "label == %@", "Play")).firstMatch
        if play.waitForExistence(timeout: 15) {
            play.tap()
        } else {
            // the face's own elements were not visible to the test: tap where Play sits, from RIEMANN_PLAY_AT ("x,y"
            // in points of the screen), if given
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
        save("tap-after")
        note("play", "tap: \(how)\nmeter before the tap: \(before)\nmeter each second after: \(levels.joined(separator: " | "))\n")
    }
}
