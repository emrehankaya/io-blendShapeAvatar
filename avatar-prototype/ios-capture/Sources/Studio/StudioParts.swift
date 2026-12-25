import SwiftUI

// The pieces the cards are made of, the same in the Mac app and the iPhone app. What a control does is in its tip: on the
// Mac it comes up under the pointer, on the iPhone, which has none, with a touch on the control's name.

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
        #if os(iOS)
        .font(.subheadline)
        #endif
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 12).fill(.background.secondary))
        .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(.separator.opacity(0.6)))
    }
}

/// What moves by itself inside a card: worked out anew every so many seconds, but only while it is on the screen. (The cards are all
/// there at once, most of them scrolled out of sight.)
struct Ticking<Content: View>: View {
    let every: Double
    @ViewBuilder let content: () -> Content
    @State private var seen = true

    var body: some View {
        TimelineView(.animation(minimumInterval: every, paused: !seen)) { _ in content() }
            .background {
                GeometryReader { space in
                    let inSight = space.bounds(of: .scrollView).map { $0.intersects(CGRect(origin: .zero, size: space.size)) } ?? true
                    Color.clear.onChange(of: inSight, initial: true) { seen = inSight }
                }
            }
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

    #if os(iOS)
    static let labelWidth: CGFloat = 106
    static let valueWidth: CGFloat = 62
    #else
    static let labelWidth: CGFloat = 92
    static let valueWidth: CGFloat = 68
    #endif

    var body: some View {
        HStack(spacing: 8) {
            TipLabel(label, tip: tip).frame(width: Self.labelWidth, alignment: .leading)
            Slider(value: $value, in: range) { Text(label) }.labelsHidden().controlSize(.small)
            Text(shown).font(.callout.monospacedDigit()).foregroundStyle(.secondary)
                .lineLimit(1).minimumScaleFactor(0.75).frame(width: Self.valueWidth, alignment: .trailing)
        }
        .help(tip)
    }
}

/// A control's name, with what it does as its tip.
struct TipLabel: View {
    let text: String
    let tip: String
    #if os(iOS)
    @State private var open = false
    #endif

    init(_ text: String, tip: String) {
        self.text = text
        self.tip = tip
    }

    var body: some View {
        #if os(iOS)
        if tip.isEmpty {
            Text(text).lineLimit(1).minimumScaleFactor(0.8)
        } else {
            Button { open = true } label: {
                HStack(spacing: 4) {
                    Text(text).lineLimit(1).minimumScaleFactor(0.8)
                    Image(systemName: "info.circle").font(.caption2).foregroundStyle(.tertiary)
                }
                .padding(.vertical, 6)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityHint(tip)
            .popover(isPresented: $open) {
                Text(tip).font(.footnote).fixedSize(horizontal: false, vertical: true)
                    .frame(width: 270, alignment: .leading).padding(14)
                    .presentationCompactAdaptation(.popover)
            }
        }
        #else
        Text(text).lineLimit(1).help(tip)
        #endif
    }
}

extension View {
    /// The look of a card's small buttons: the Mac's own; on the iPhone outlined, since there a plain one is bare text.
    @ViewBuilder func cardButtons() -> some View {
        #if os(iOS)
        buttonStyle(.bordered).controlSize(.small).font(.footnote.weight(.medium))
        #else
        self
        #endif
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
