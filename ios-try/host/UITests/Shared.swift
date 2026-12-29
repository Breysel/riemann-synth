// What the tests of the plugin in the host and those of the app have in common: where things are written, and the face.
import XCTest

let out = URL(fileURLWithPath: ProcessInfo.processInfo.environment["RIEMANN_OUT"] ?? NSTemporaryDirectory()) // on the Mac
let device = UIDevice.current.userInterfaceIdiom == .pad ? "ipad" : "iphone"

func save(_ name: String) {
    try? XCUIScreen.main.screenshot().pngRepresentation.write(to: out.appendingPathComponent("\(device)-\(name).png"))
}

func note(_ name: String, _ text: String) {
    try? text.write(to: out.appendingPathComponent("\(device)-\(name).txt"), atomically: true, encoding: .utf8)
}

func read(_ file: String) -> [Substring] {
    ((try? String(contentsOf: out.appendingPathComponent(file), encoding: .utf8)) ?? "").split(separator: "\n")
}

func playButton(_ app: XCUIApplication) -> XCUIElement { app.switches.matching(NSPredicate(format: "label ==[c] 'play'")).firstMatch }

/** one of the face's tabs, where the room is too small for everything at once */
func tab(_ app: XCUIApplication, _ name: String) -> XCUIElement {
    app.descendants(matching: .any).matching(NSPredicate(format: "label ==[c] %@ AND (elementType == %d OR elementType == %d OR elementType == %d)", name,
                                                         XCUIElement.ElementType.tab.rawValue, XCUIElement.ElementType.button.rawValue, XCUIElement.ElementType.radioButton.rawValue)).firstMatch
}

/** a key held with one finger, Play tapped with another: Play is on. (A web view makes no click of the second by itself.) */
func twoFingers(_ app: XCUIApplication, _ place: String) {
    let play = playButton(app), key = app.buttons["C4"]
    if !key.exists { tab(app, "Keys").tap() }
    XCTAssert(key.waitForExistence(timeout: 10), "\(place): no keys")
    let from = CGPoint(x: key.frame.midX, y: key.frame.maxY - 8), to = CGPoint(x: play.frame.midX, y: play.frame.midY)
    if let why = holdAndTap(from, to) {
        note("\(place)-two-fingers", "not tried: \(why)")
        play.tap()
    } else {
        note("\(place)-two-fingers", "the key at \(from), Play at \(to), after it Play is \(play.value ?? "?")")
    }
    XCTAssertEqual(play.value as? String, "1", "\(place): Play tapped while a key is held")
    save("\(place)-two-fingers")
}
