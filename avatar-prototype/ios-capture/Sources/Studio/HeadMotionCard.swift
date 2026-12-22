import SwiftUI

/// How the head moves while the avatar talks from a sound file (the shared controller's head pose): four styles from calm
/// to super excited, how much of it, and a switch for a still head. While it is silent the waiting moves the head (the mood card).
struct HeadMotionCard: View {
    let inputs: FaceInputs
    @Binding var style: HeadStyle?
    @State private var chosen = HeadStyle.happy
    @State private var amount = 1.0

    var body: some View {
        Card(title: "Konuşurken baş", symbol: "figure.wave") {
            HStack(spacing: 6) {
                ForEach(HeadStyle.allCases) { s in
                    StyleTile(style: s, picked: style == s) {
                        chosen = s
                        style = s
                    }
                }
            }
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 6) {
                    Circle().fill(style?.tint ?? Color.secondary).frame(width: 8, height: 8)
                    Text(style.map { "\($0.name) · \($0.turkish)" } ?? "Kapalı").font(.callout.weight(.semibold))
                }
                Text(style?.note ?? "Baş konuşurken de sabit kalır; yalnız elle verilen açılar ve canlı kamera oynatır.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                Text("Ses dosyasıyla konuşurken bu tarzda; susunca baş Duygu kartındaki bekleme hareketine döner.")
                    .font(.caption2).foregroundStyle(.tertiary)
            }
            .animation(.easeInOut(duration: 0.15), value: style)
            SliderRow(label: "Hareket", value: $amount, range: 0.25...1.5, shown: "\(Int((amount * 100).rounded()))%",
                      tip: "Seçilen tarzın ne kadarı oynasın: %100 tarzın kendisi.")
                .onChange(of: amount) { apply() }
                .disabled(style == nil)
            Toggle(isOn: Binding(get: { style != nil }, set: { style = $0 ? chosen : nil })) {
                TipLabel("Konuşurken başını oynatsın", tip: "Kapalı: baş konuşurken bu tarzda oynamaz (bekleme hareketi açıksa o sürer).")
            }
        }
        .onChange(of: style) { apply() }
        .onAppear {
            if let style { chosen = style }
            apply()
        }
    }

    private func apply() {
        inputs.headStyle = style
        inputs.headMotionAmount = Float(amount)
    }
}

/// One style to pick: its symbol, how lively it is (one to four bars) and its name.
private struct StyleTile: View {
    let style: HeadStyle
    let picked: Bool
    let pick: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: pick) {
            VStack(spacing: 5) {
                Image(systemName: style.symbol)
                    .font(.system(size: 17, weight: .semibold))
                    .foregroundStyle(picked ? style.tint : .secondary)
                    .frame(height: 20)
                HStack(spacing: 2) {
                    ForEach(1...4, id: \.self) { k in
                        RoundedRectangle(cornerRadius: 1)
                            .fill(k <= style.level ? style.tint.opacity(picked ? 1 : 0.55) : Color.secondary.opacity(0.2))
                            .frame(width: 5, height: CGFloat(3 + 2 * k))
                    }
                }
                .frame(height: 11, alignment: .bottom)
                Text(style.name).font(.caption2.weight(picked ? .semibold : .regular)).lineLimit(1).minimumScaleFactor(0.65)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 8)
            .background(RoundedRectangle(cornerRadius: 9).fill(picked ? style.tint.opacity(0.2) : hovering ? Color.primary.opacity(0.06) : .clear))
            .overlay(RoundedRectangle(cornerRadius: 9).strokeBorder(picked ? style.tint : Color.secondary.opacity(0.25), lineWidth: picked ? 1.5 : 1))
            .contentShape(RoundedRectangle(cornerRadius: 9))
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help("\(style.name) (\(style.turkish)): \(style.note)")
    }
}
