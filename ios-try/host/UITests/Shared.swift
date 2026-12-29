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

/** it reads Stop once it plays, and Waiting while it waits for a host */
func playButton(_ app: XCUIApplication) -> XCUIElement {
    app.switches.matching(NSPredicate(format: "label ==[c] 'play' OR label ==[c] 'stop' OR label ==[c] 'waiting'")).firstMatch
}

/** one of the face's tabs, where the room is too small for everything at once */
func tab(_ app: XCUIApplication, _ name: String) -> XCUIElement {
    app.descendants(matching: .any).matching(NSPredicate(format: "label ==[c] %@ AND (elementType == %d OR elementType == %d OR elementType == %d)", name,
                                                         XCUIElement.ElementType.tab.rawValue, XCUIElement.ElementType.button.rawValue, XCUIElement.ElementType.radioButton.rawValue)).firstMatch
}

/** Two keys with two fingers: both sound together, each until its own finger lifts. Then a key held with one finger and
    Play tapped with another: Play is on. (A web view makes no click of the second by itself.) Then two quick taps, and a double tap: off, on. */
func twoFingers(_ app: XCUIApplication, _ place: String) {
    let play = playButton(app), key = app.buttons["C4"], third = app.buttons["E4"]
    if !key.exists { tab(app, "Keys").tap() }
    XCTAssert(key.waitForExistence(timeout: 10), "\(place): no keys")
    let low = third.frame.maxY - 8 // below the black keys; C4 has a letter on it and says it is taller than it is
    let from = CGPoint(x: key.frame.midX, y: low), beside = CGPoint(x: third.frame.midX, y: low)
    let middle = CGPoint(x: play.frame.midX, y: play.frame.midY)

    var before = told().count
    var why = holdAndTap(from, beside)
    sleep(2)
    XCTAssertNil(why, "\(place): two fingers")
    let keys = Array(told().dropFirst(before))
    XCTAssertEqual(keys.prefix(2).sorted() + keys.dropFirst(2), ["on k60", "on k64", "off k64", "off k60"], "\(place): two keys") // down together, in either order

    before = told().count
    why = holdAndTap(from, middle)
    sleep(2)
    note("\(place)-two-fingers", "C4 \(key.frame), E4 \(third.frame), Play \(play.frame); \(told().suffix(9)); \(why ?? "")")
    save("\(place)-two-fingers")
    XCTAssertEqual(Array(told().dropFirst(before)), ["on k60", "play", "off k60"], "\(place): a key held, Play tapped")
    XCTAssertEqual(play.value as? String, "1", "\(place): Play tapped while a key is held")
    before = told().count
    why = tapQuickly(middle, 2)
    sleep(3)
    XCTAssertNil(why, "\(place): quick taps")
    XCTAssertEqual(Array(told().dropFirst(before)), ["stop", "play"], "\(place): two quick taps on Play")
    XCTAssertEqual(play.value as? String, "1", "\(place): after two quick taps")
    before = told().count
    play.doubleTap()
    sleep(3)
    XCTAssertEqual(Array(told().dropFirst(before)), ["stop", "play"], "\(place): a double tap on Play")
    XCTAssertEqual(play.value as? String, "1", "\(place): after a double tap")
}

/** what the face told the plugin about notes and Play, from the system log */
func told() -> [String] {
    var all: [String] = []
    for line in read("\(device)-trace.txt") {
        guard let mark = line.range(of: "RIEMANN-AUV3 face ") else { continue }
        let what: String = line[mark.upperBound...].trimmingCharacters(in: .whitespaces)
        if what.hasPrefix("on ") || what.hasPrefix("off ") || what == "play" || what == "stop" { all.append(what) }
    }
    return all
}
