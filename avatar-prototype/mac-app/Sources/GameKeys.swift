import AppKit
import SwiftUI

/// The avatar led about with the keys as in a game: W A S D the way he goes, Shift faster, Space a jump. The keys are the
/// ones at those places of the keyboard, whatever letters it has there. They are his only while his window is in front and
/// nothing is being typed.
@MainActor
final class GameKeys: ObservableObject {
    enum Key: UInt16, CaseIterable { case w = 13, a = 0, s = 1, d = 2, space = 49 }

    @Published private(set) var held: Set<Key> = []
    @Published private(set) var fast = false
    /// Whether there is a body to lead.
    var works = false { didSet { if !works { letGo() } } }

    private weak var studio: StudioModel?
    private weak var window: NSWindow?
    private var monitor: Any?
    private var watchers: [NSObjectProtocol] = []

    func start(_ studio: StudioModel, in window: NSWindow?) {
        self.studio = studio
        self.window = window
        guard monitor == nil else { return }
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .keyUp, .flagsChanged]) { [weak self] event in
            guard let self else { return event }
            return MainActor.assumeIsolated { self.takes(event) } ? nil : event
        }
        // A key let go of in another window or app is not told to this one.
        for name in [NSApplication.didResignActiveNotification, NSWindow.didResignKeyNotification] {
            watchers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.letGo() }
            })
        }
    }

    func stop() {
        letGo()
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
        watchers.forEach(NotificationCenter.default.removeObserver)
        watchers = []
    }

    /// Whether the event was his (then nothing else gets it: no beep, no button pressed by the space bar).
    private func takes(_ event: NSEvent) -> Bool {
        let flags = event.modifierFlags
        if event.type == .flagsChanged {
            // (with the command key down the keys' release is not told)
            if flags.contains(.command) { letGo() }
            fast = flags.contains(.shift)
            tell()
            return false
        }
        guard let key = Key(rawValue: event.keyCode) else { return false }
        if event.type == .keyUp {
            guard held.contains(key) else { return false }
            held.remove(key)
            tell()
            return true
        }
        guard works, let window, event.window === window, window.attachedSheet == nil, !(window.firstResponder is NSText),
              flags.isDisjoint(with: [.command, .control, .option]) else { return false }
        if event.isARepeat { return true }
        fast = flags.contains(.shift)
        held.insert(key)
        if key == .space { studio?.bodyMotion.jumps += 1 }
        tell()
        return true
    }

    private func letGo() {
        if !held.isEmpty { held = [] }
        tell()
    }

    private func tell() {
        guard let inputs = studio?.inputs else { return }
        var way = SIMD2<Float>((held.contains(.d) ? 1 : 0) - (held.contains(.a) ? 1 : 0), (held.contains(.w) ? 1 : 0) - (held.contains(.s) ? 1 : 0))
        if abs(way.x) + abs(way.y) > 1 { way *= 0.7071 }
        inputs.steer = way
        inputs.steerFast = fast
    }
}

/// The keys over the avatar, lit while they are held.
struct GameKeysView: View {
    @ObservedObject var keys: GameKeys
    @AppStorage("gameKeysShown") private var shown = true

    var body: some View {
        HStack(alignment: .bottom, spacing: 12) {
            Button { withAnimation(.snappy) { shown.toggle() } } label: {
                Image(systemName: shown ? "keyboard.chevron.compact.down" : "keyboard").font(.system(size: 14, weight: .medium))
                    .frame(width: 28, height: 26).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .help(shown ? "Tuşları gizle (çalışmaya devam eder)" : "Klavyeyle gezdirme tuşlarını göster")
            .accessibilityLabel(shown ? "Tuşları gizle" : "Tuşları göster")
            if shown {
                VStack(spacing: 4) {
                    cap("W", .w)
                    HStack(spacing: 4) { cap("A", .a); cap("S", .s); cap("D", .d) }
                }
                VStack(alignment: .leading, spacing: 4) {
                    HStack(spacing: 7) { cap("⇧", lit: keys.fast && !keys.held.isEmpty); Text("Hızlı yürü") }
                    HStack(spacing: 7) { cap("Boşluk", .space, width: 62); Text("Zıpla") }
                }
                .font(.caption)
            }
        }
        .foregroundStyle(.white)
        .padding(.horizontal, 11).padding(.vertical, 9)
        .background(RoundedRectangle(cornerRadius: 13, style: .continuous).fill(.black.opacity(0.42)))
        .animation(.easeOut(duration: 0.1), value: keys.held)
    }

    private func cap(_ text: String, _ key: GameKeys.Key, width: CGFloat = 26) -> some View { cap(text, lit: keys.held.contains(key), width: width) }

    private func cap(_ text: String, lit: Bool, width: CGFloat = 26) -> some View {
        Text(text).font(.system(size: 12, weight: .semibold, design: .rounded))
            .frame(width: width, height: 26)
            .background(RoundedRectangle(cornerRadius: 6, style: .continuous).fill(lit ? AnyShapeStyle(Theme.accent) : AnyShapeStyle(.white.opacity(0.16))))
            .overlay(RoundedRectangle(cornerRadius: 6, style: .continuous).strokeBorder(.white.opacity(lit ? 0 : 0.28)))
            .offset(y: lit ? 1 : 0)
    }
}

/// Tells the window a view is in.
struct WindowReader: NSViewRepresentable {
    let found: (NSWindow?) -> Void
    final class Probe: NSView {
        var found: ((NSWindow?) -> Void)?
        override func viewDidMoveToWindow() { super.viewDidMoveToWindow(); found?(window) }
        override func hitTest(_ point: NSPoint) -> NSView? { nil }
    }
    func makeNSView(context: Context) -> Probe { let v = Probe(); v.found = found; return v }
    func updateNSView(_ view: Probe, context: Context) { view.found = found }
}
