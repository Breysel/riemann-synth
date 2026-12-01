// The test host of the iOS experiment (branch ios-auv3-try). It does what an iOS music app does with a plugin: finds
// the Riemann Synth among the installed Audio Units, loads it (on iOS always in its own process), plays a note into it
// and measures what comes out, then asks for its view and shows it in a slot of the shape a host would give it.
//
// Launch arguments:  -layout full|strip   the whole screen under a header, or a strip along the bottom
//                    -orient landscape     iPad turned sideways
//                    -viewDelay <seconds>  wait before asking for the view (for measuring memory without it)
//
// Everything it learns is printed as lines starting RIEMANN-HOST, and logged to the system log under the same mark,
// beside the plugin's own RIEMANN-AUV3 lines (plugin/src/Editor.cpp), so one clock times both.
import AVFoundation
import AudioToolbox
import CoreAudioKit // requestViewController
import UIKit
import os

let hostLog = OSLog(subsystem: "club.brumm.riemann-host", category: "host")

func trace(_ s: String) {
    os_log("RIEMANN-HOST %{public}@", log: hostLog, type: .default, s)
    print("RIEMANN-HOST \(String(format: "%.3f", Date().timeIntervalSince1970)) \(s)")
    fflush(stdout)
}

func fourCC(_ s: String) -> FourCharCode { s.utf8.reduce(0) { ($0 << 8) | FourCharCode($1) } }

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]? = nil) -> Bool {
        window = UIWindow(frame: UIScreen.main.bounds)
        window?.rootViewController = HostViewController()
        window?.makeKeyAndVisible()
        return true
    }
}

struct Level {
    var peak: Float = 0, sumSquares = 0.0, samples = 0, nonFinite = 0
    var peakDB: Double { 20 * log10(max(Double(peak), 1e-10)) }
    var rmsDB: Double { samples > 0 ? 10 * log10(max(sumSquares / Double(samples), 1e-20)) : -200 }
    mutating func add(_ o: Level) { peak = max(peak, o.peak); sumSquares += o.sumSquares; samples += o.samples; nonFinite += o.nonFinite }
    var text: String { String(format: "peak %.1f dB, rms %.1f dB, non-finite %d", peakDB, rmsDB, nonFinite) }
}

final class HostViewController: UIViewController {
    let layoutMode = UserDefaults.standard.string(forKey: "layout") ?? "full"
    let landscape = UserDefaults.standard.string(forKey: "orient") == "landscape"
    let viewDelay = UserDefaults.standard.double(forKey: "viewDelay")

    let status = UILabel(), level = UILabel(), slot = UIView()
    var unit: AVAudioUnit?
    var plugin: UIViewController?
    let engine = AVAudioEngine()
    var buffer: AVAudioPCMBuffer?
    var lastSlot = CGSize.zero

    // the pump: renders in step with the clock after the view is up, so a tap on Play can be heard as a level
    var pumpTimer: Timer?
    var pumpStart = 0.0, pumped: AVAudioFramePosition = 0
    var recent = Level(), lastLog = 0.0

    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { landscape ? .landscape : .portrait }
    override var prefersStatusBarHidden: Bool { false }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = UIColor(white: 0.88, alpha: 1)
        // magenta: the room given to the plugin. Magenta left in a picture is the plugin not drawing there.
        slot.backgroundColor = UIColor(red: 1, green: 0, blue: 1, alpha: 1)
        slot.clipsToBounds = true
        for l in [status, level] {
            l.font = .monospacedSystemFont(ofSize: 13, weight: .medium)
            l.textColor = .black
            view.addSubview(l)
        }
        status.accessibilityIdentifier = "status"
        level.accessibilityIdentifier = "level"
        status.text = "looking for Riemann Synth"
        level.text = "level -"
        view.addSubview(slot)
        let b = UIScreen.main.bounds
        trace("host-start layout=\(layoutMode) orient=\(landscape ? "landscape" : "portrait") screen=\(Int(b.width))x\(Int(b.height)) scale=\(UIScreen.main.scale) idiom=\(UIDevice.current.userInterfaceIdiom == .pad ? "pad" : "phone") ios=\(UIDevice.current.systemVersion)")
        find(0)
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        if landscape, let scene = view.window?.windowScene {
            setNeedsUpdateOfSupportedInterfaceOrientations()
            scene.requestGeometryUpdate(.iOS(interfaceOrientations: .landscapeRight)) { e in trace("rotate-error \(e)") }
        }
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        let safe = view.bounds.inset(by: view.safeAreaInsets)
        status.frame = CGRect(x: safe.minX + 10, y: safe.minY + 2, width: safe.width - 20, height: 18)
        level.frame = CGRect(x: safe.minX + 10, y: safe.minY + 20, width: safe.width - 20, height: 18)
        let top = safe.minY + 42
        if layoutMode == "strip" {
            let h = min(340, (safe.maxY - top) * 0.5)
            slot.frame = CGRect(x: safe.minX, y: safe.maxY - h, width: safe.width, height: h)
        } else {
            slot.frame = CGRect(x: safe.minX, y: top, width: safe.width, height: safe.maxY - top)
        }
        plugin?.view.frame = slot.bounds
        if slot.bounds.size != lastSlot {
            lastSlot = slot.bounds.size
            trace("slot \(Int(slot.frame.minX)),\(Int(slot.frame.minY)) \(Int(lastSlot.width))x\(Int(lastSlot.height)) view=\(Int(view.bounds.width))x\(Int(view.bounds.height))")
        }
    }

    // ---------- find and load ----------
    func find(_ attempt: Int) {
        let mine = AudioComponentDescription(componentType: kAudioUnitType_MusicDevice, componentSubType: fourCC("Rsyn"),
                                             componentManufacturer: fourCC("Brsl"), componentFlags: 0, componentFlagsMask: 0)
        if let c = AVAudioUnitComponentManager.shared().components(matching: mine).first {
            trace("found name=\(c.name) manufacturer=\(c.manufacturerName) version=\(c.versionString) tries=\(attempt)")
            instantiate(c.audioComponentDescription)
        } else if attempt < 120 {
            if attempt % 10 == 0 {
                let any = AudioComponentDescription(componentType: kAudioUnitType_MusicDevice, componentSubType: 0, componentManufacturer: 0, componentFlags: 0, componentFlagsMask: 0)
                trace("looking tries=\(attempt) instruments=\(AVAudioUnitComponentManager.shared().components(matching: any).map { $0.name })")
            }
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { self.find(attempt + 1) }
        } else {
            trace("not-found")
            status.text = "Riemann Synth not found"
        }
    }

    func instantiate(_ d: AudioComponentDescription) {
        status.text = "loading the plugin"
        let t = CACurrentMediaTime()
        trace("instantiate-start")
        AVAudioUnit.instantiate(with: d, options: []) { unit, error in
            DispatchQueue.main.async {
                guard let unit else {
                    trace("instantiate-failed \(String(describing: error))")
                    self.status.text = "the plugin did not load"
                    return
                }
                trace(String(format: "instantiate-done ms=%.0f class=%@", (CACurrentMediaTime() - t) * 1000, String(describing: type(of: unit))))
                self.unit = unit
                self.soundCheck(unit)
                DispatchQueue.main.asyncAfter(deadline: .now() + self.viewDelay) { self.openView(unit) }
            }
        }
    }

    // ---------- sound: a note in, audio out, offline ----------
    func render(_ frames: Int) -> Level {
        var lv = Level()
        guard let buf = buffer else { return lv }
        var left = frames
        while left > 0 {
            let n = AVAudioFrameCount(min(left, 512))
            do {
                let st = try engine.renderOffline(n, to: buf)
                if st != .success {
                    trace("render-status \(st.rawValue)")
                    break
                }
            } catch {
                trace("render-error \(error)")
                break
            }
            for c in 0 ..< Int(buf.format.channelCount) {
                guard let p = buf.floatChannelData?[c] else { continue }
                for i in 0 ..< Int(buf.frameLength) {
                    let x = p[i]
                    if !x.isFinite { lv.nonFinite += 1; continue }
                    lv.peak = max(lv.peak, abs(x))
                    lv.sumSquares += Double(x * x)
                    lv.samples += 1
                }
            }
            left -= Int(n)
        }
        return lv
    }

    func soundCheck(_ unit: AVAudioUnit) {
        let fmt = AVAudioFormat(standardFormatWithSampleRate: 48000, channels: 2)!
        engine.attach(unit)
        engine.connect(unit, to: engine.mainMixerNode, format: fmt)
        do {
            try engine.enableManualRenderingMode(.offline, format: fmt, maximumFrameCount: 512)
            try engine.start()
        } catch {
            trace("engine-failed \(error)")
            return
        }
        buffer = AVAudioPCMBuffer(pcmFormat: engine.manualRenderingFormat, frameCapacity: 512)
        guard let midi = unit.auAudioUnit.scheduleMIDIEventBlock else {
            trace("no-midi-block")
            return
        }
        let t = CACurrentMediaTime()
        let before = render(24000)                                  // 0.5 s, nothing played
        let on: [UInt8] = [0x90, 60, 100], off: [UInt8] = [0x80, 60, 0]
        midi(AUEventSampleTimeImmediate, 0, 3, on)                  // middle C
        let held = render(144000)                                   // 3 s held
        midi(AUEventSampleTimeImmediate, 0, 3, off)
        let after = render(96000)                                   // 2 s after letting go
        let ms = (CACurrentMediaTime() - t) * 1000
        trace(String(format: "render ms=%.0f for 5.5 s of audio at 48 kHz", ms))
        trace("render before-note: \(before.text)")
        trace("render note-held-3s: \(held.text)")
        trace("render after-release-2s: \(after.text)")
        level.text = String(format: "note %.1f dB", held.peakDB)
    }

    // ---------- the view ----------
    func openView(_ unit: AVAudioUnit) {
        status.text = "asking for the plugin's view"
        let t = CACurrentMediaTime()
        trace("view-request")
        unit.auAudioUnit.requestViewController { vc in
            DispatchQueue.main.async {
                let ms = (CACurrentMediaTime() - t) * 1000
                guard let vc else {
                    trace(String(format: "view-none ms=%.0f", ms))
                    self.status.text = "the plugin gave no view"
                    return
                }
                trace(String(format: "view-received ms=%.0f preferred=%.0fx%.0f class=%@", ms, vc.preferredContentSize.width,
                             vc.preferredContentSize.height, String(describing: type(of: vc))))
                self.addChild(vc)
                vc.view.frame = self.slot.bounds
                vc.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
                self.slot.addSubview(vc.view)
                vc.didMove(toParent: self)
                self.plugin = vc
                trace("view-added slot=\(Int(self.slot.bounds.width))x\(Int(self.slot.bounds.height))")
                self.status.text = "plugin view added"
                self.startPump()
            }
        }
    }

    func startPump() {
        guard buffer != nil else { return }
        pumpStart = CACurrentMediaTime()
        pumped = 0
        pumpTimer = Timer.scheduledTimer(withTimeInterval: 0.01, repeats: true) { [weak self] _ in self?.pump() }
    }

    func pump() {
        let due = AVAudioFramePosition((CACurrentMediaTime() - pumpStart) * 48000)
        var n = 0
        while pumped + 512 <= due && n < 16 {
            recent.add(render(512))
            pumped += 512
            n += 1
        }
        if recent.samples >= 48000 { // half a second, both sides
            level.text = String(format: "level %.1f dB", recent.peakDB)
            let now = CACurrentMediaTime()
            if now - lastLog > 1 {
                trace("pump \(recent.text) behind=\(due - pumped)")
                lastLog = now
            }
            recent = Level()
        }
    }
}
