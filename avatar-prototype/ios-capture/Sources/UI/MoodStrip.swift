import SwiftUI

/// The feelings over the avatar itself, in one box with the playing sound: the five faces a finger's reach from the picture they
/// change, how strongly the chosen one shows, and the sound's line painted in each feeling's colour from where it was chosen.
/// It comes up when a sound plays; while none does it is behind the face's button (SpeakingScreen).
struct MoodStrip: View {
    @ObservedObject var studio: StudioModel

    var body: some View {
        let chosen = studio.feeling.shown
        VStack(spacing: 4) {
            // Over the faces, not under them: it comes and goes with the feeling, and the faces must stay under the finger.
            if let chosen, chosen != .neutral {
                HStack(spacing: 10) {
                    Text(chosen.turkish).font(.caption.weight(.semibold)).lineLimit(1).frame(width: 56, alignment: .leading)
                    Slider(value: $studio.feeling.intensity, in: 0...1) { Text("Şiddet") }.tint(chosen.tint).controlSize(.small)
                    Text("%\(Int((studio.feeling.intensity * 100).rounded()))").font(.caption.monospacedDigit()).frame(width: 40, alignment: .trailing)
                }
                .frame(height: 30)
                .padding(.horizontal, 6)
                .transition(.opacity)
            }
            HStack(spacing: 0) {
                ForEach(Mood.allCases) { m in
                    let on = m == chosen
                    Button { studio.pickQuickly(m) } label: {
                        MoodFace(mood: m)
                            .frame(width: 34, height: 34)
                            .padding(3)
                            .overlay(Circle().strokeBorder(.white, lineWidth: on ? 2.5 : 0))
                            .opacity(on || chosen == nil ? 1 : 0.72)
                            .frame(maxWidth: .infinity).frame(height: 44)
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(m.turkish)
                    .accessibilityAddTraits(on ? .isSelected : [])
                }
            }
        }
        .foregroundStyle(.white)
        .environment(\.colorScheme, .dark)
        .animation(.easeInOut(duration: 0.18), value: chosen)
        .sensoryFeedback(.selection, trigger: chosen)
    }
}

/// The sound's line: how much of it has been heard, each part in the colour of the feeling it was heard with.
struct MoodLine: View {
    let marks: [MoodMark]
    let position: Double
    let length: Double

    var body: some View {
        Canvas { context, size in
            let across = size.width / max(length, 0.01)
            context.fill(Path(CGRect(origin: .zero, size: size)), with: .color(.white.opacity(0.22)))
            for (k, mark) in marks.enumerated() {
                let end = min(k + 1 < marks.count ? marks[k + 1].seconds : position, position)
                guard end > mark.seconds else { continue }
                context.fill(Path(CGRect(x: mark.seconds * across, y: 0, width: (end - mark.seconds) * across, height: size.height)),
                             with: .color(mark.mood?.tint ?? .white))
            }
        }
        .frame(height: 6)
        .clipShape(Capsule())
        .accessibilityElement()
        .accessibilityLabel("Sesin konumu")
        .accessibilityValue("\(Format.clock(position)) / \(Format.clock(length))")
    }
}
