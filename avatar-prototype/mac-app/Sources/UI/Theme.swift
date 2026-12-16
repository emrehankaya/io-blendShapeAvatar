import SwiftUI

enum Theme {
    static let accent = Color(red: 0.25, green: 0.62, blue: 0.95)
    static let canvas = Color(red: 0.11, green: 0.115, blue: 0.13)
    static let good = Color(red: 0.30, green: 0.78, blue: 0.47)
    static let warn = Color(red: 0.96, green: 0.66, blue: 0.22)
}

/// A titled block of the inspector.
struct Card<Content: View>: View {
    let title: String
    var symbol: String
    @ViewBuilder var content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Label(title, systemImage: symbol).font(.headline)
            content
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 12).fill(.background.secondary))
        .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(.separator.opacity(0.6)))
    }
}

/// One slider of the inspector: the label at a fixed width, the slider taking what is left, the value at a fixed width
/// on the right, so that every row lines up and none is wider than its card.
struct SliderRow: View {
    let label: String
    @Binding var value: Double
    let range: ClosedRange<Double>
    let shown: String
    var tip: String = ""

    static let labelWidth: CGFloat = 92
    static let valueWidth: CGFloat = 68

    var body: some View {
        HStack(spacing: 8) {
            Text(label).lineLimit(1).frame(width: Self.labelWidth, alignment: .leading)
            Slider(value: $value, in: range) { Text(label) }.labelsHidden().controlSize(.small)
            Text(shown).font(.callout.monospacedDigit()).foregroundStyle(.secondary)
                .lineLimit(1).minimumScaleFactor(0.75).frame(width: Self.valueWidth, alignment: .trailing)
        }
        .help(tip)
    }
}

/// A figure and its name in the performance card.
struct MetricRow: View {
    let label: String
    let value: String
    var detail: String? = nil
    var tint: Color = .primary

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Text(label).foregroundStyle(.secondary).lineLimit(1)
            Spacer(minLength: 4)
            if let detail { Text(detail).font(.caption.monospacedDigit()).foregroundStyle(.secondary).lineLimit(1) }
            Text(value).font(.callout.monospacedDigit().weight(.medium)).foregroundStyle(tint).lineLimit(1)
        }
    }
}

/// The last minute of one figure as a thin line, its highest value marked.
struct Sparkline: View {
    let values: [Double]
    var tint: Color = Theme.accent

    var body: some View {
        GeometryReader { g in
            let top = max(values.max() ?? 1, 1e-6), low = min(values.min() ?? 0, top * 0.8)
            let span = max(top - low, top * 0.05)
            let step = g.size.width / CGFloat(max(values.count - 1, 1))
            let point = { (k: Int) in CGPoint(x: CGFloat(k) * step, y: g.size.height * (1 - CGFloat((values[k] - low) / span))) }
            ZStack {
                if values.count > 1 {
                    Path { p in
                        p.move(to: CGPoint(x: 0, y: g.size.height))
                        for k in values.indices { p.addLine(to: point(k)) }
                        p.addLine(to: CGPoint(x: CGFloat(values.count - 1) * step, y: g.size.height))
                        p.closeSubpath()
                    }
                    .fill(tint.opacity(0.15))
                    Path { p in
                        p.move(to: point(0))
                        for k in values.indices.dropFirst() { p.addLine(to: point(k)) }
                    }
                    .stroke(tint, lineWidth: 1.5)
                }
            }
        }
        .frame(height: 28)
        .background(RoundedRectangle(cornerRadius: 5).fill(.quaternary.opacity(0.4)))
        .clipShape(RoundedRectangle(cornerRadius: 5))
    }
}

/// A small coloured label on the canvas.
struct Chip: View {
    let text: String
    var symbol: String? = nil
    var tint: Color = .white

    var body: some View {
        HStack(spacing: 5) {
            if let symbol { Image(systemName: symbol) }
            Text(text).lineLimit(1)
        }
        .font(.caption.weight(.medium))
        .foregroundStyle(tint)
        .padding(.horizontal, 9).padding(.vertical, 5)
        .background(Capsule().fill(.black.opacity(0.45)))
    }
}

enum Format {
    static func clock(_ seconds: Double) -> String {
        let s = max(Int(seconds.rounded()), 0)
        return String(format: "%d:%02d", s / 60, s % 60)
    }
    static let day: DateFormatter = {
        let f = DateFormatter()
        f.locale = Locale(identifier: "tr_TR")
        f.dateStyle = .medium
        f.timeStyle = .short
        return f
    }()
}
