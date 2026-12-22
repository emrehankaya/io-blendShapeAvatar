import SwiftUI

/// The feeling on the avatar's face and its idle life (the shared controller's mood layer): five faces to pick from, how
/// strongly the feeling shows, the waiting (two-minute rounds of looks, blinks, the face's small moments and the head)
/// as it plays, and a switch to see the avatar without any of it (speech and blinks alone, as before).
struct MoodCard: View {
    let inputs: FaceInputs
    @State private var mood = Mood.neutral
    @State private var intensity = 1.0
    @State private var pace = 1.0
    @State private var noise = 1.0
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
            SliderRow(label: "Geçiş süresi", value: $pace, range: 0.25...3, shown: String(format: "%.2g×", pace),
                      tip: "Bir duygudan ötekine geçişin ne kadar sürdüğü. 1×: şaşkınlıkta kaşlar 0,7 sn, üzüntüde ağız 3 sn; 2×: iki katı.")
                .onChange(of: pace) { apply() }
                .disabled(!alive)
            SliderRow(label: "Gürültü", value: $noise, range: 0...2, shown: "\(Int((noise * 100).rounded()))%",
                      tip: "Geçişin ne kadar düzensiz olduğu: yüzün her bölümü ve her şekil kendi gecikmesi ve hızıyla gelir, yolda duraksar ve dalgalanır, bir yan biraz geride kalır; vardıktan sonra ifade de daha çok kıpırdar. %0: pürüzsüz ve sıralı.")
                .onChange(of: noise) { apply() }
                .disabled(!alive)
            if alive { IdleSection(inputs: inputs, mood: mood) }
            Toggle(isOn: $alive) {
                TipLabel("Bekleme ve duygu", tip: "Kapalı: yüz yalnız konuşma ve göz kırpmayla oynar, baş durur (önceki davranış). Açık: seçilen duygu ve bekleme eklenir: bakışlar, doğal göz kırpma, yüzün küçük anları ve baş hareketi. Konuşurken bakış size döner, baş konuşmanın hareketine geçer; çene ve dudakları konuşma yönetir.")
            }
            .onChange(of: alive) { apply() }
        }
        .onAppear { apply() }
    }

    private func apply() {
        inputs.mood = alive ? mood : nil
        inputs.moodIntensity = Float(intensity)
        inputs.moodPace = Float(pace)
        inputs.moodNoise = Float(noise)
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

/// The waiting as it plays: where the two-minute round is, what the avatar does now, and the round's plan on a strip
/// (where it looks, the face's moments, the head's new ways of holding itself), with the moment shown.
private struct IdleSection: View {
    let inputs: FaceInputs
    let mood: Mood

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.2)) { _ in
            let clock = inputs.idleClock
            let beats = inputs.idleBeatsOf?.mood == mood.rawValue ? inputs.idleBeats : []
            let talking = inputs.talking
            VStack(alignment: .leading, spacing: 7) {
                HStack(spacing: 6) {
                    Image(systemName: "hourglass").foregroundStyle(mood.tint)
                    Text("Bekleme").font(.callout.weight(.semibold))
                    Spacer()
                    if let clock {
                        Text("Tur \(clock.round + 1)").font(.caption).foregroundStyle(.secondary)
                        Text("\(IdleSection.minutes(clock.seconds)) / 2:00").font(.caption.monospacedDigit())
                    }
                }
                Text(talking ? "Konuşuyor: bakış size döndü, baş konuşmanın hareketinde." : IdleSection.now(beats, at: clock?.seconds ?? 0, mood: mood))
                    .font(.caption).foregroundStyle(.secondary).lineLimit(2).fixedSize(horizontal: false, vertical: true)
                IdleStrip(beats: beats, seconds: clock?.seconds, tint: mood.tint)
                    .frame(height: 58)
                IdleLegend()
            }
            .padding(10)
            .background(RoundedRectangle(cornerRadius: 10).fill(Color.primary.opacity(0.04)))
            .overlay(RoundedRectangle(cornerRadius: 10).strokeBorder(Color.secondary.opacity(0.18)))
        }
        .help("Avatar sizi bekleyen biri gibi davranır: çoğu zaman size bakar; ara sıra yana, uzağa, aşağı ya da yukarı bakar. Önce gözler gider, baş arkasından gelir. Düzensiz aralıklarla göz kırpar; arada gülümser, kaşlarını kaldırır, dudaklarını bastırır ya da ıslatır, iç çeker, yutkunur. Baş hafifçe salınır, nefesle oynar, yarım dakikada bir duruşunu değiştirir. Her tur 2 dakikadır ve her tur başkadır.")
    }

    static func minutes(_ seconds: Double) -> String {
        let s = Int(seconds)
        return String(format: "%d:%02d", s / 60, s % 60)
    }

    /// What the round has the avatar do at `at`: where it looks, and the face's moments under way.
    static func now(_ beats: [FaceController.IdleBeat], at: Double, mood: Mood) -> String {
        let under = beats.filter { $0.start <= at && at < $0.start + $0.length }
        let look = under.first { IdleKind(rawValue: Int($0.kind))?.lane == 0 }.flatMap { IdleKind(rawValue: Int($0.kind)) }
        var parts = [look?.doing(mood) ?? "Size bakıyor"]
        for beat in under {
            if let kind = IdleKind(rawValue: Int(beat.kind)), kind.lane != 0 { parts.append(kind.doing(mood)) }
        }
        return parts.joined(separator: " · ")
    }
}

/// The kinds of beat (AVC_IDLE_*), as the card names and colours them.
enum IdleKind: Int, CaseIterable {
    case look = 0, glance, away, down, up, smile, brows, press, lips, sigh, swallow, sneer, wide, smirk, squint, posture
    /// 0: where it looks; 1: the face; 2: the head.
    var lane: Int { self == .posture ? 2 : rawValue <= 4 ? 0 : 1 }
    func doing(_ mood: Mood) -> String {
        switch self {
        case .look: "Size bakıyor"
        case .glance: "Yana kısa bir bakış"
        case .away: "Uzağa bakıyor"
        case .down: "Aşağı bakıyor, düşünür gibi"
        case .up: "Yukarı bakıyor"
        case .smile: "gülümsüyor"
        case .brows: mood == .sad ? "kaşlarının içi kalkıyor" : "kaşlarını kaldırıyor"
        case .press: "dudaklarını bastırıyor"
        case .lips: "dudaklarını ıslatıyor"
        case .sigh: "iç çekiyor"
        case .swallow: "yutkunuyor"
        case .sneer: "burnunu kırıştırıyor"
        case .wide: "gözleri açılıyor"
        case .smirk: "yarım gülümsüyor"
        case .squint: "gözlerini kısıyor"
        case .posture: "duruşunu değiştiriyor"
        }
    }
    var color: Color {
        switch self {
        case .look: .clear
        case .glance: Color(red: 0.45, green: 0.78, blue: 0.85)
        case .away: Color(red: 0.30, green: 0.55, blue: 0.95)
        case .down: Color(red: 0.42, green: 0.40, blue: 0.85)
        case .up: Color(red: 0.55, green: 0.85, blue: 0.95)
        case .smile, .smirk: Color(red: 0.98, green: 0.76, blue: 0.22)
        case .brows, .wide: Color(red: 0.70, green: 0.48, blue: 0.96)
        case .press, .lips, .swallow: Color(red: 0.93, green: 0.45, blue: 0.62)
        case .sigh: Color(red: 0.55, green: 0.65, blue: 0.75)
        case .sneer: Color(red: 0.94, green: 0.36, blue: 0.32)
        case .squint: Color(red: 0.72, green: 0.56, blue: 0.40)
        case .posture: Color(red: 0.35, green: 0.75, blue: 0.62)
        }
    }
}

/// The round on three lanes (looks, face, head) over two minutes, the half minutes marked, and the moment shown.
private struct IdleStrip: View {
    let beats: [FaceController.IdleBeat]
    let seconds: Double?
    let tint: Color

    var body: some View {
        GeometryReader { geo in
            let label: CGFloat = 34
            let width = max(geo.size.width - label, 1)
            let laneHeight = (geo.size.height - 10) / 3
            let x = { (t: Double) in label + CGFloat(t / 120) * width }
            ZStack(alignment: .topLeading) {
                ForEach(0..<3, id: \.self) { lane in
                    Text(["Bakış", "Yüz", "Baş"][lane]).font(.system(size: 9)).foregroundStyle(.secondary)
                        .frame(width: label - 4, height: laneHeight, alignment: .leading)
                        .offset(y: CGFloat(lane) * laneHeight)
                    RoundedRectangle(cornerRadius: 3).fill(Color.primary.opacity(0.06))
                        .frame(width: width, height: laneHeight - 3)
                        .offset(x: label, y: CGFloat(lane) * laneHeight + 1.5)
                }
                ForEach([30.0, 60.0, 90.0], id: \.self) { t in
                    Rectangle().fill(Color.secondary.opacity(0.25)).frame(width: 1, height: 3 * laneHeight)
                        .offset(x: x(t), y: 0)
                }
                ForEach(Array(beats.enumerated()), id: \.offset) { _, beat in
                    if let kind = IdleKind(rawValue: Int(beat.kind)) {
                        RoundedRectangle(cornerRadius: 2).fill(kind.color.opacity(0.9))
                            .frame(width: max(CGFloat(beat.length / 120) * width, 2.5), height: laneHeight - 7)
                            .offset(x: x(beat.start), y: CGFloat(kind.lane) * laneHeight + 3.5)
                    }
                }
                if let seconds {
                    Rectangle().fill(tint).frame(width: 2, height: 3 * laneHeight + 2).offset(x: x(seconds) - 1, y: -1)
                    Circle().fill(tint).frame(width: 7, height: 7).offset(x: x(seconds) - 3.5, y: -4)
                }
                ForEach(Array(["0:30", "1:00", "1:30"].enumerated()), id: \.offset) { k, t in
                    Text(t).font(.system(size: 8).monospacedDigit()).foregroundStyle(.tertiary)
                        .offset(x: x(Double(k + 1) * 30) - 9, y: 3 * laneHeight + 0.5)
                }
            }
        }
    }
}

/// What the strip's colours mean.
private struct IdleLegend: View {
    private let items: [(String, IdleKind)] = [("Yana", .glance), ("Uzağa", .away), ("Aşağı", .down), ("Yukarı", .up),
                                               ("Gülümseme", .smile), ("Kaş/göz", .brows), ("Dudak", .press), ("İç çekme", .sigh),
                                               ("Duruş", .posture)]
    var body: some View {
        let columns = [GridItem(.adaptive(minimum: 62), spacing: 4, alignment: .leading)]
        LazyVGrid(columns: columns, alignment: .leading, spacing: 3) {
            ForEach(items, id: \.0) { name, kind in
                HStack(spacing: 4) {
                    RoundedRectangle(cornerRadius: 2).fill(kind.color).frame(width: 9, height: 6)
                    Text(name).font(.system(size: 9)).foregroundStyle(.secondary).lineLimit(1)
                }
            }
        }
    }
}
