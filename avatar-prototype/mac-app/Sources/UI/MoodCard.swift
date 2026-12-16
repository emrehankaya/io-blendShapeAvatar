import SwiftUI

/// The feeling on the avatar's face and its idle life (the shared controller's mood layer): five faces to pick from, how
/// strongly the feeling shows, and a switch to see the avatar without any of it (speech and blinks alone, as before).
struct MoodCard: View {
    let inputs: FaceInputs
    @State private var mood = Mood.neutral
    @State private var intensity = 1.0
    @State private var alive = true

    var body: some View {
        Card(title: "Duygu", symbol: "theatermasks") {
            HStack(spacing: 6) {
                ForEach(Mood.allCases) { m in
                    MoodTile(mood: m, chosen: alive && m == mood) {
                        mood = m
                        alive = true
                        apply()
                    }
                }
            }
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 6) {
                    Circle().fill(alive ? mood.tint : Color.secondary).frame(width: 8, height: 8)
                    Text(alive ? "\(mood.name) · \(mood.turkish)" : "Kapalı").font(.callout.weight(.semibold))
                }
                Text(alive ? mood.note : "Yalnız konuşma ve göz kırpma; yüz konuşmadığında hareketsiz durur.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            .animation(.easeInOut(duration: 0.15), value: mood)
            SliderRow(label: "Şiddet", value: $intensity, range: 0...1, shown: "\(Int((intensity * 100).rounded()))%",
                      tip: "İfadenin ne kadar güçlü olacağı. Canlılık (nefes, bakışlar) her şiddette sürer.")
                .onChange(of: intensity) { apply() }
                .disabled(!alive || mood == .neutral)
            Toggle("Boşta canlılık ve duygu", isOn: $alive)
                .onChange(of: alive) { apply() }
                .help("Kapalı: yüz yalnız konuşma ve göz kırpmayla oynar (önceki davranış). Açık: seçilen duygu ve boştaki canlılık eklenir; konuşurken de sürer, çene ve dudakları konuşma yönetir.")
        }
        .onAppear { apply() }
    }

    private func apply() {
        inputs.mood = alive ? mood : nil
        inputs.moodIntensity = Float(intensity)
        inputs.moodStamp += 1
    }
}

/// One feeling to pick: a small drawn face in the feeling's colour and its name.
private struct MoodTile: View {
    let mood: Mood
    let chosen: Bool
    let pick: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: pick) {
            VStack(spacing: 5) {
                MoodFace(mood: mood).frame(width: 30, height: 30)
                Text(mood.name).font(.caption2.weight(chosen ? .semibold : .regular)).lineLimit(1).minimumScaleFactor(0.7)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 8)
            .background(RoundedRectangle(cornerRadius: 9).fill(chosen ? mood.tint.opacity(0.22) : hovering ? Color.primary.opacity(0.06) : .clear))
            .overlay(RoundedRectangle(cornerRadius: 9).strokeBorder(chosen ? mood.tint : Color.secondary.opacity(0.25), lineWidth: chosen ? 1.5 : 1))
            .contentShape(RoundedRectangle(cornerRadius: 9))
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help("\(mood.name) (\(mood.turkish)): \(mood.note)")
    }
}

/// A face drawn in a few strokes: brows, eyes and mouth as the feeling sets them.
struct MoodFace: View {
    let mood: Mood

    var body: some View {
        Canvas { context, size in
            let s = min(size.width, size.height)
            let o = CGPoint(x: (size.width - s) / 2, y: (size.height - s) / 2)
            func p(_ x: Double, _ y: Double) -> CGPoint { CGPoint(x: o.x + x * s, y: o.y + y * s) }
            let face = Path(ellipseIn: CGRect(x: o.x + 0.02 * s, y: o.y + 0.02 * s, width: 0.96 * s, height: 0.96 * s))
            context.fill(face, with: .linearGradient(Gradient(colors: [mood.tint.opacity(0.95), mood.tint.opacity(0.7)]),
                                                     startPoint: p(0.5, 0), endPoint: p(0.5, 1)))
            let ink = GraphicsContext.Shading.color(Color.black.opacity(0.72))
            let stroke = StrokeStyle(lineWidth: max(s * 0.075, 1.2), lineCap: .round, lineJoin: .round)
            // Brows: (inner end, outer end) heights, per side.
            let brows: (inner: Double, outer: Double)? = {
                switch mood {
                case .neutral: return nil
                case .happy: return (0.25, 0.23)
                case .sad: return (0.20, 0.30)
                case .angry: return (0.32, 0.22)
                case .surprised: return (0.15, 0.17)
                }
            }()
            if let brows {
                for side in [-1.0, 1.0] {
                    var b = Path()
                    b.move(to: p(0.5 + side * 0.09, brows.inner))
                    b.addLine(to: p(0.5 + side * 0.29, brows.outer))
                    context.stroke(b, with: ink, style: stroke)
                }
            }
            // Eyes.
            for side in [-1.0, 1.0] {
                let c = p(0.5 + side * 0.18, 0.42)
                switch mood {
                case .happy:
                    var e = Path()
                    e.move(to: CGPoint(x: c.x - 0.07 * s, y: c.y + 0.02 * s))
                    e.addQuadCurve(to: CGPoint(x: c.x + 0.07 * s, y: c.y + 0.02 * s), control: CGPoint(x: c.x, y: c.y - 0.07 * s))
                    context.stroke(e, with: ink, style: stroke)
                case .surprised:
                    context.fill(Path(ellipseIn: CGRect(x: c.x - 0.06 * s, y: c.y - 0.07 * s, width: 0.12 * s, height: 0.14 * s)), with: ink)
                default:
                    context.fill(Path(ellipseIn: CGRect(x: c.x - 0.045 * s, y: c.y - 0.045 * s, width: 0.09 * s, height: 0.09 * s)), with: ink)
                }
            }
            // Mouth.
            switch mood {
            case .surprised:
                context.fill(Path(ellipseIn: CGRect(x: o.x + 0.42 * s, y: o.y + 0.62 * s, width: 0.16 * s, height: 0.19 * s)), with: ink)
            default:
                let (width, bend, y): (Double, Double, Double) = {
                    switch mood {
                    case .happy: return (0.22, 0.14, 0.66)
                    case .sad: return (0.18, -0.10, 0.76)
                    case .angry: return (0.16, -0.03, 0.73)
                    default: return (0.17, 0.0, 0.70)
                    }
                }()
                var m = Path()
                m.move(to: p(0.5 - width, y))
                m.addQuadCurve(to: p(0.5 + width, y), control: p(0.5, y + 2 * bend))
                context.stroke(m, with: ink, style: stroke)
            }
        }
    }
}
