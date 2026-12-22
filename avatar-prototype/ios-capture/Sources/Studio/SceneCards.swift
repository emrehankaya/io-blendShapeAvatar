import SwiftUI

/// The scene, the camera's distance and its turn round the head.
struct SceneCard: View {
    @ObservedObject var studio: StudioModel

    var body: some View {
        Card(title: "Sahne", symbol: "lightbulb") {
            Picker("Işık", selection: $studio.scene) {
                ForEach(AvatarScene.scenes, id: \.key) { Text($0.label).tag($0.key) }
            }
            .pickerStyle(.segmented).labelsHidden()
            SliderRow(label: "Uzaklık", value: $studio.framing, range: 0.8...1.8, shown: String(format: "%.2f×", studio.framing),
                      tip: "Kameranın başa uzaklığı; 1 telefonun yakın görünüşü.")
            SliderRow(label: "Döndür", value: $studio.turn, range: -90...90, shown: "\(Int(studio.turn.rounded()))°",
                      tip: "Kamerayı başın çevresinde döndürür.")
            Toggle("Kamera yavaşça salınsın", isOn: $studio.sway)
        }
    }
}

/// The scene's light: the key light's place, strength, colour and shadow, and the room's light. Kept per scene.
struct LightCard: View {
    @ObservedObject var studio: StudioModel

    var body: some View {
        Card(title: "Işık", symbol: "sun.max") {
            if let light = studio.light {
                SliderRow(label: "Yön", value: studio.lightValue(\.azimuth), range: -180...180, shown: Self.side(light.azimuth),
                          tip: "Ana ışığın başın çevresindeki yeri: 0 önden, eksi resmin solundan, artı sağından; ±180 arkadan.")
                SliderRow(label: "Yükseklik", value: studio.lightValue(\.elevation), range: -30...90, shown: "\(Int(light.elevation.rounded()))°",
                          tip: "Ana ışık ne kadar yukarıdan geliyor: 0 yüz hizasından, 90 tam tepeden, eksi aşağıdan.")
                SliderRow(label: "Şiddet", value: studio.lightValue(\.lux), range: 0...150000, shown: Self.thousands(light.lux) + " lx",
                          tip: "Ana ışığın gücü (lüks).")
                SliderRow(label: "Renk", value: studio.lightValue(\.kelvin), range: 2000...9000, shown: "\(Int(light.kelvin / 50) * 50) K",
                          tip: "Ana ışığın renk sıcaklığı: düşük sıcak (akkor lamba), yüksek soğuk (gölgede gün ışığı).")
                    .tint(Self.tint(kelvin: light.kelvin))
                SliderRow(label: "Oda ışığı", value: studio.lightValue(\.room), range: 0...80000, shown: Self.thousands(light.room) + " lx",
                          tip: "Odanın (HDRI) her yönden gelen ışığı; gölgedeki yerleri bu aydınlatır. Arka plan da bununla açılır, kararır.")
                Toggle(isOn: studio.lightValue(\.shadows)) {
                    TipLabel("Gölge", tip: "Ana ışık gölge düşürsün: burun yanağa, çene boyna, saç alna.")
                }
                SliderRow(label: "Gölge kenarı", value: studio.lightValue(\.softness), range: 0.2...4, shown: String(format: "%.1f", light.softness),
                          tip: "Gölgenin kenarı: küçük keskin (küçük, uzak ışık), büyük yumuşak (büyük, yakın ışık).")
                    .disabled(!light.shadows)
                HStack {
                    Button("Sahnenin ışığı") { studio.resetLight() }
                        .disabled(!studio.lightChanged)
                        .help("Bu sahnenin dosyadaki ışığına dön.")
                    Spacer()
                    Button { studio.copyLight() } label: {
                        Label(studio.copied ? "Kopyalandı" : "Değerleri kopyala", systemImage: studio.copied ? "checkmark" : "doc.on.doc")
                    }
                    .help("Işığı sahne dosyası satırları olarak panoya kopyalar; sahnenin kendisi bu ışıkla güncellenebilir.")
                }
                .cardButtons()
                Text("Ayarlar bu sahne için saklanır; konuşma videosu da bu ışıkla çizilir.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            } else {
                Text("Avatar yüklenince sahnenin ışığı burada ayarlanır.").font(.caption).foregroundStyle(.secondary)
            }
        }
    }

    /// Where the light stands, in words: "önden", "56° sol", "140° sağ".
    private static func side(_ azimuth: Double) -> String {
        let a = Int(azimuth.rounded())
        if abs(a) <= 2 { return "önden" }
        if abs(a) >= 178 { return "arkadan" }
        return "\(abs(a))° " + (a < 0 ? "sol" : "sağ")
    }

    private static func thousands(_ value: Double) -> String {
        value >= 1000 ? String(format: "%.0f bin", value / 1000) : String(format: "%.0f", value)
    }

    private static func tint(kelvin: Double) -> Color {
        let c = SceneLight.rgb(kelvin: kelvin)
        return Color(red: c.0, green: c.1, blue: c.2)
    }
}

/// The head turned on the neck by hand, and whether the person's own head turns it while the camera follows them.
struct HeadCard: View {
    @ObservedObject var studio: StudioModel

    var body: some View {
        Card(title: "Baş ve boyun", symbol: "person.crop.circle") {
            row("Sağa – sola", value: $studio.headYaw, range: -80...80, tip: "Yüz avatarın soluna (resmin sağına) döner")
            row("Aşağı – yukarı", value: $studio.headPitch, range: -45...45, tip: "Artı: aşağı bakar")
            row("Yana yatır", value: $studio.headRoll, range: -40...40, tip: "Artı: sağ omzuna doğru")
            HStack {
                Spacer()
                Button("Açıları sıfırla") { studio.headYaw = 0; studio.headPitch = 0; studio.headRoll = 0 }
                    .controlSize(.small)
                    .disabled(studio.headYaw == 0 && studio.headPitch == 0 && studio.headRoll == 0)
            }
            .cardButtons()
            Toggle(isOn: $studio.followHead) {
                TipLabel("Kamerada başımı izlesin", tip: "Açık: başınızı çevirince avatar da boynuyla başını çevirir. Kapalı: kamera avatarın etrafında döner.")
            }
        }
    }

    private func row(_ label: String, value: Binding<Double>, range: ClosedRange<Double>, tip: String) -> some View {
        SliderRow(label: label, value: value, range: range, shown: "\(Int(value.wrappedValue.rounded()))°", tip: tip)
    }
}
