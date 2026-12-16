import Foundation

/// What the view asks of a renderer: the shared one (AvatarFilament) or the hero's (HeroFilament).
protocol AvatarDrawing: AnyObject {
    func loadJob(_ jobText: String) -> String?
    func setWeights(_ weights: UnsafePointer<Float>, count: Int32)
    func setYaw(_ degrees: Float)
    func setHeadYaw(_ yaw: Float, pitch: Float, roll: Float)
    func lighting(into values: UnsafeMutablePointer<Float>)
    func setLighting(_ values: UnsafePointer<Float>)
    func lipOpening(into out: UnsafeMutablePointer<Float>, shapes: Int32) -> Int32
    func upperTeeth(into out: UnsafeMutablePointer<Float>, shapes: Int32, rest restMM: UnsafeMutablePointer<Float>) -> Int32
    func resize(toWidth width: Int32, height: Int32)
    func draw() -> Bool
    func lateness(into out: UnsafeMutablePointer<Double>)
}
extension AvatarFilament: AvatarDrawing {}
extension HeroFilament: AvatarDrawing {}

/// The game-hero look, a trial in the Mac app only (cartoon_lab/README.md): made from an avatar once by cartoon_lab/bake.py
/// into <avatar>/hero, then drawn live by cartoon_lab/hero_renderer.cpp.
enum Hero {
    static let style = "kahraman"
    /// The scene of its own: a dark studio with two rim lights.
    static let scene = "kahraman"
    static var tool: URL { Paths.root.appendingPathComponent("cartoon_lab/bake.py") }
    static var film: URL { Paths.root.appendingPathComponent("cartoon_lab/film.py") }
    static func folder(of avatar: URL) -> URL { avatar.appendingPathComponent("hero") }
    static func isReady(_ avatar: URL) -> Bool { FileManager.default.fileExists(atPath: folder(of: avatar).appendingPathComponent("hero.txt").path) }
}

/// Makes the hero of an avatar (some 20 seconds), telling which step it is at.
final class HeroMaker: ObservableObject {
    @Published private(set) var step: String?           // while it runs
    @Published private(set) var problem: String?
    private var process: ToolProcess?
    private var said = ""

    func make(_ avatar: URL, done: @escaping () -> Void) {
        guard step == nil else { return }
        if let problem = Paths.problem { self.problem = problem; return }
        step = "Başlıyor"; problem = nil; said = ""
        let process = ToolProcess(Paths.python, ["-u", Hero.tool.path, avatar.path], line: { [weak self] line in
            if line.hasPrefix("STEP ") { self?.step = String(line.dropFirst(5)) } else if !line.isEmpty { self?.said = line }
        }, ended: { [weak self] status in
            guard let self else { return }
            self.step = nil; self.process = nil
            if status == 0, Hero.isReady(avatar) { done() } else { self.problem = "Karakter hazırlanamadı: \(self.said)" }
        })
        self.process = process
        do { try process.start() } catch { step = nil; problem = error.localizedDescription }
    }

    func cancel() { process?.stop(); process = nil; step = nil }
}
