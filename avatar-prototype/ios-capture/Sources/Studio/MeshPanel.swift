import SwiftUI

/// How the avatar is shown: as it looks, or the mesh it is made of (avatar::Renderer::MeshView, in its order).
enum MeshView: Int, CaseIterable, Identifiable {
    case off, over, edges, points
    var id: Int { rawValue }
    var label: String {
        switch self {
        case .off: "Avatar"
        case .over: "Avatar + ağ"
        case .edges: "Ağ"
        case .points: "Noktalar"
        }
    }
    var help: String {
        switch self {
        case .off: "Avatarın olağan görünüşü"
        case .over: "Üçgenlerin kenarları avatarın üstünde"
        case .edges: "Yalnız üçgen ağı"
        case .points: "Her vertex bir nokta"
        }
    }
}

/// One part of the mesh, as the renderer counts it (avatar::Renderer::MeshPart).
struct MeshPart: Identifiable, Equatable {
    let id: String
    let vertices: Int, points: Int, triangles: Int, moved: Int
    let color: Color

    init?(_ values: [String: Any]) {
        guard let name = values["name"] as? String, let rgb = values["color"] as? [NSNumber], rgb.count == 3 else { return nil }
        func number(_ key: String) -> Int { (values[key] as? NSNumber)?.intValue ?? 0 }
        id = name
        vertices = number("vertices"); points = number("points"); triangles = number("triangles"); moved = number("moved")
        color = Color(.sRGB, red: rgb[0].doubleValue, green: rgb[1].doubleValue, blue: rgb[2].doubleValue)
    }

    var label: String {
        ["face": "Yüz", "body": "Ense, boyun, omuzlar", "eyes": "Gözler", "teeth": "Dişler", "gums": "Diş eti ve dil", "lashes": "Kirpikler",
         "lidshade": "Kapak gölgesi (çizilmez)", "hair": "Saç", "crown": "Tepe saçı"][id] ?? id
    }
}

/// The choice of view over the avatar, and what the mesh is made of while it is shown.
struct MeshPanel: View {
    @Binding var view: MeshView
    let parts: [MeshPart]
    let shapes: Int
    #if os(iOS)
    @State private var open = false
    private let labels = Font.footnote.weight(.medium)
    #else
    private let labels = Font.callout.weight(.medium)
    #endif

    init(view: Binding<MeshView>, parts: [MeshPart], shapes: Int) {
        _view = view
        self.parts = parts
        self.shapes = shapes
    }

    private static let order = ["face", "body", "eyes", "lashes", "lidshade", "teeth", "gums", "hair", "crown"]
    private var sorted: [MeshPart] { parts.sorted { (Self.order.firstIndex(of: $0.id) ?? 99) < (Self.order.firstIndex(of: $1.id) ?? 99) } }
    private func sum(_ what: KeyPath<MeshPart, Int>) -> Int { parts.reduce(0) { $0 + $1[keyPath: what] } }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 2) {
                ForEach(MeshView.allCases) { item in
                    Button { view = item } label: {
                        Text(item.label).font(labels).lineLimit(1).fixedSize()
                            .foregroundStyle(view == item ? Color.black : .white)
                            .padding(.horizontal, 11).padding(.vertical, 5)
                            .background { if view == item { Capsule().fill(.white) } }
                            .contentShape(Capsule())
                    }
                    .buttonStyle(.plain).help(item.help)
                    .accessibilityAddTraits(view == item ? .isSelected : [])
                }
            }
            .padding(3)
            .background(Capsule().fill(.black.opacity(0.5)))
            #if os(iOS)
            if view != .off && !parts.isEmpty {
                Button { withAnimation(.easeOut(duration: 0.15)) { open.toggle() } } label: {
                    HStack(spacing: 6) {
                        Text("\(sum(\.vertices).formatted()) vertex · \(sum(\.triangles).formatted()) üçgen").lineLimit(1).fixedSize()
                        Image(systemName: open ? "chevron.down" : "chevron.up")
                    }
                    .font(.caption.weight(.medium).monospacedDigit()).foregroundStyle(.white)
                    .padding(.horizontal, 11).padding(.vertical, 6)
                    .background(Capsule().fill(.black.opacity(0.5)))
                    .contentShape(Capsule())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(open ? "Ağın sayılarını kapat" : "Ağın sayılarını göster")
                if open { numbers }
            }
            #else
            if view != .off && !parts.isEmpty { numbers }
            #endif
        }
    }

    private var numbers: some View {
        VStack(alignment: .leading, spacing: 9) {
            HStack(alignment: .firstTextBaseline, spacing: 18) {
                total("vertex", sum(\.vertices))
                total("üçgen", sum(\.triangles))
                total("blendshape", shapes)
            }
            Divider().overlay(.white.opacity(0.25))
            Grid(alignment: .trailing, horizontalSpacing: 14, verticalSpacing: 4) {
                GridRow {
                    Text("Parça").gridColumnAlignment(.leading)
                    Text("Vertex"); Text("Üçgen")
                }
                .foregroundStyle(.white.opacity(0.6))
                ForEach(sorted) { part in
                    GridRow {
                        HStack(spacing: 6) {
                            Circle().fill(part.color).frame(width: 8, height: 8)
                            Text(part.label)
                        }
                        Text(part.vertices.formatted()); Text(part.triangles.formatted())
                    }
                }
            }
            .font(.caption.monospacedDigit())
            Divider().overlay(.white.opacity(0.25))
            VStack(alignment: .leading, spacing: 3) {
                Text("Ayrı nokta: \(sum(\.points).formatted())").help("Dokunun dikiş yerlerinde aynı noktada birden çok vertex durur; bunlar bir sayılınca kalan.")
                Text("Blendshape'lerin oynattığı: \(sum(\.moved).formatted()) vertex").help("En az bir yüz ifadesinin yerinden oynattığı vertex'ler")
            }
            .font(.caption.monospacedDigit()).foregroundStyle(.white.opacity(0.75))
        }
        .foregroundStyle(.white)
        .padding(13)
        .fixedSize()
        .background(RoundedRectangle(cornerRadius: 12).fill(.black.opacity(0.62)))
    }

    private func total(_ what: String, _ count: Int) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            Text(count.formatted()).font(.title3.weight(.semibold).monospacedDigit())
            Text(what).font(.caption).foregroundStyle(.white.opacity(0.65))
        }
    }
}
