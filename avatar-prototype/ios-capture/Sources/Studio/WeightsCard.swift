import SwiftUI

/// Shapes given a weight by hand, in the order they were added; drawn in place of what the speech, the live face and
/// the blinks give for them (FaceInputs.manual).
struct ManualShapes: Equatable {
    var order: [Int] = []
    var values: [Int: Double] = [:]
    /// Only these shapes are drawn: every other weight is 0, so the shape is seen alone.
    var only = false

    var weights: [Int: Float] { Dictionary(uniqueKeysWithValues: order.map { ($0, Float(values[$0] ?? 0)) }) }
}

/// The 52 ARKit shapes (and the split brow and cheek ones of the template) in groups by part of the face, each with
/// a short word on what it does.
enum ShapeGuide {
    static let groups: [(title: String, prefix: String)] = [
        ("Kaşlar", "brow"), ("Gözler", "eye"), ("Yanaklar", "cheek"), ("Burun", "nose"), ("Çene", "jaw"), ("Ağız", "mouth"),
    ]

    private static let words: [String: String] = [
        "browDown": "Kaş aşağı iner, çatılır.",
        "browInnerUp": "Kaşın iç ucu kalkar (endişe, üzüntü).",
        "browOuterUp": "Kaşın dış ucu kalkar.",
        "cheekPuff": "Yanak şişer.",
        "cheekSquint": "Yanak gözün altına doğru kalkar.",
        "eyeBlink": "Göz kapağı kapanır.",
        "eyeLookDown": "Göz aşağı bakar.",
        "eyeLookIn": "Göz burna doğru bakar.",
        "eyeLookOut": "Göz dışa doğru bakar.",
        "eyeLookUp": "Göz yukarı bakar.",
        "eyeSquint": "Göz kısılır, alt kapak kalkar.",
        "eyeWide": "Göz irileşir, üst kapak kalkar.",
        "jawForward": "Çene öne çıkar.",
        "jawLeft": "Çene sola kayar.",
        "jawRight": "Çene sağa kayar.",
        "jawOpen": "Çene açılır.",
        "mouthClose": "Çene açıkken dudaklar kapanır; jawOpen ile birlikte kullanılır.",
        "mouthDimple": "Ağız köşesi geriye çekilir (gamze).",
        "mouthFrown": "Ağız köşesi aşağı iner.",
        "mouthFunnel": "Dudaklar huni gibi öne açılır (\"o\").",
        "mouthLeft": "Ağzın tamamı sola kayar.",
        "mouthRight": "Ağzın tamamı sağa kayar.",
        "mouthLowerDown": "Alt dudak aşağı iner.",
        "mouthPress": "Dudaklar birbirine bastırılır.",
        "mouthPucker": "Dudaklar büzülür (öpücük).",
        "mouthRollLower": "Alt dudak içe kıvrılır.",
        "mouthRollUpper": "Üst dudak içe kıvrılır.",
        "mouthShrugLower": "Alt dudak yukarı itilir.",
        "mouthShrugUpper": "Üst dudak yukarı itilir.",
        "mouthSmile": "Ağız köşesi yukarı ve yana kalkar (gülümseme).",
        "mouthStretch": "Ağız köşesi yana gerilir.",
        "mouthUpperUp": "Üst dudak kalkar.",
        "noseSneer": "Burun kanadı kalkar, burun kırışır.",
    ]

    static func word(_ name: String) -> String {
        var base = name, side = ""
        if name.hasSuffix("Left") { base = String(name.dropLast(4)); side = " Kişinin kendi solu." }
        if name.hasSuffix("Right") { base = String(name.dropLast(5)); side = " Kişinin kendi sağı." }
        if base == "jaw" || base == "mouth" { base = name; side = "" }       // jawLeft, mouthRight: the side is the move
        return (words[base] ?? "") + side
    }

    /// The shapes of one group, as indices into AvatarScene.blendshapeNames.
    static func shapes(_ prefix: String) -> [Int] {
        AvatarScene.blendshapeNames.indices.filter { AvatarScene.blendshapeNames[$0].hasPrefix(prefix) }
    }
}

/// The weights the avatar is drawn with, the strongest first, a few times a second; below them, shapes to set by hand.
struct WeightsCard: View {
    let inputs: FaceInputs
    @Binding var manual: ManualShapes
    @State private var open = false

    var body: some View {
        Card(title: "Blendshape'ler", symbol: "slider.horizontal.3") {
            TimelineView(.periodic(from: .now, by: 0.1)) { _ in
                let names = AvatarScene.blendshapeNames
                let w = inputs.lastWeights
                let top = w.indices.filter { $0 < names.count }.sorted { w[$0] > w[$1] }.prefix(9)
                VStack(spacing: 5) {
                    ForEach(Array(top), id: \.self) { k in
                        HStack(spacing: 8) {
                            Text(names[k]).font(.caption.monospaced()).lineLimit(1).minimumScaleFactor(0.8).frame(width: 140, alignment: .leading)
                                .foregroundStyle(manual.order.contains(k) ? Theme.warn : .primary)
                            GeometryReader { g in
                                ZStack(alignment: .leading) {
                                    Capsule().fill(.quaternary)
                                    Capsule().fill(Theme.accent).frame(width: g.size.width * CGFloat(min(max(w[k], 0), 1)))
                                }
                            }
                            .frame(height: 6)
                            Text(String(format: "%.2f", w[k])).font(.caption2.monospacedDigit()).frame(width: 32, alignment: .trailing)
                        }
                    }
                    if top.isEmpty { Text("—").foregroundStyle(.secondary) }
                }
            }
            Divider()
            DisclosureGroup(isExpanded: $open) {
                handSet.padding(.top, 8)
            } label: {
                HStack(spacing: 6) {
                    Label("Elle dene", systemImage: "hand.point.up.left").font(.callout.weight(.medium))
                    if !manual.order.isEmpty {
                        Text("\(manual.order.count)").font(.caption2.monospacedDigit().weight(.semibold))
                            .padding(.horizontal, 6).padding(.vertical, 1)
                            .background(Capsule().fill(Theme.warn.opacity(0.25)))
                    }
                }
                .contentShape(Rectangle())
                .onTapGesture { withAnimation(.easeOut(duration: 0.15)) { open.toggle() } }
            }
        }
    }

    private var handSet: some View {
        let names = AvatarScene.blendshapeNames
        return VStack(alignment: .leading, spacing: 10) {
            Text("Bir blendshape seçip değer verin: avatar onu konuşmanın, canlı yüzün ve göz kırpmanın yerine bu değerle çizer.")
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Menu {
                ForEach(ShapeGuide.groups, id: \.prefix) { group in
                    // One submenu a part of the face: the 55 shapes in one list ran off the bottom of the screen.
                    Menu(group.title) {
                        ForEach(ShapeGuide.shapes(group.prefix), id: \.self) { k in
                            Button(names[k]) { add(k) }.disabled(manual.order.contains(k)).help(ShapeGuide.word(names[k]))
                        }
                    }
                }
            } label: {
                Label("Blendshape ekle", systemImage: "plus.circle")
            }
            .menuStyle(.button)
            .fixedSize()
            if manual.order.isEmpty {
                Text("Henüz blendshape eklenmedi.").font(.caption).foregroundStyle(.tertiary)
            } else {
                VStack(spacing: 8) {
                    ForEach(manual.order, id: \.self) { k in row(k, name: names[k]) }
                }
                Toggle(isOn: $manual.only) {
                    TipLabel("Yalnız bunlar çizilsin", tip: "Açık: öteki bütün ağırlıklar 0; konuşma, canlı yüz ve göz kırpma durur, şekil tek başına görünür. Kapalı: seçilenler, gelen ağırlıkların yerine geçer; geri kalan yüz oynamaya devam eder.")
                }
                HStack {
                    Button("Hepsini 0 yap") { for k in manual.order { manual.values[k] = 0 } }
                    Button("Hepsini 1 yap") { for k in manual.order { manual.values[k] = 1 } }
                    Spacer()
                    Button(role: .destructive) { manual = ManualShapes() } label: { Text("Temizle") }
                }
                .controlSize(.small)
                .cardButtons()
            }
        }
    }

    private func row(_ k: Int, name: String) -> some View {
        let value = Binding(get: { manual.values[k] ?? 0 }, set: { manual.values[k] = $0 })
        return VStack(alignment: .leading, spacing: 2) {
            HStack(spacing: 6) {
                Text(name).font(.caption.monospaced()).lineLimit(1)
                Spacer(minLength: 4)
                Text(String(format: "%.2f", value.wrappedValue)).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                Button { remove(k) } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }
                    .buttonStyle(.plain).help("Kaldır")
            }
            Slider(value: value, in: 0...1) { Text(name) }.labelsHidden().controlSize(.small)
            let word = ShapeGuide.word(name)
            if !word.isEmpty { Text(word).font(.caption2).foregroundStyle(.secondary) }
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 8).fill(.quaternary.opacity(0.35)))
    }

    private func add(_ k: Int) {
        manual.order.append(k)
        manual.values[k] = 1
    }

    private func remove(_ k: Int) {
        manual.order.removeAll { $0 == k }
        manual.values[k] = nil
    }
}
