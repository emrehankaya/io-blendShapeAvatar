import SwiftUI

/// How much of the person is in the picture: the head alone without a body, or the body under it seen from near to far
/// (the renderer's `shot`, avatar_renderer.h).
enum BodyView: String, CaseIterable, Identifiable {
    case off, face, half, whole
    var id: String { rawValue }
    var label: String {
        switch self {
        case .off: "Bedensiz"
        case .face: "Yüz"
        case .half: "Yarım"
        case .whole: "Tam boy"
        }
    }
}

/// What the body is asked to do by itself (avatar::BodyMotion).
struct BodyMotionInputs: Equatable {
    var walks = false
    var speed = 1.1                   // metres a second
    var step = 1.0                    // times the usual step at that speed
    var jumpHeight = 0.25             // metres
    var jumps = 0                     // counted up for each jump
    var homes = 0                     // counted up to send him back to the middle
    var alive = true                  // standing he breathes, shifts his weight, looks about
    var handsTalk = true              // his hands go with what he says
    var gesture = -1                  // which of BodyGuide.gestures ...
    var gestures = 0                  // ... counted up for each he makes
}

/// The parts of the body to move. Left and right are the person's own.
enum BodyPart: String, CaseIterable, Identifiable {
    case torso, whole, leftArm, rightArm, leftHand, rightHand, leftLeg, rightLeg
    var id: String { rawValue }
    var title: String {
        switch self {
        case .torso: "Gövde"
        case .whole: "Bütün beden"
        case .leftArm: "Sol kol"
        case .rightArm: "Sağ kol"
        case .leftHand: "Sol el"
        case .rightHand: "Sağ el"
        case .leftLeg: "Sol bacak"
        case .rightLeg: "Sağ bacak"
        }
    }
    /// What the part is called while both sides move together.
    var pairTitle: String {
        switch self {
        case .leftArm, .rightArm: "İki kol"
        case .leftHand, .rightHand: "İki el"
        case .leftLeg, .rightLeg: "İki bacak"
        default: title
        }
    }
    var side: String? {
        switch self {
        case .torso, .whole: nil
        case .leftArm, .leftHand, .leftLeg: "Left"
        case .rightArm, .rightHand, .rightLeg: "Right"
        }
    }
}

/// The body's controls (body.txt, made by tools/body) by part, each with a short name and what it does.
enum BodyGuide {
    struct Control { let name: String, label: String, tip: String; var from = -1.0 }

    /// The controls' names in the renderer's order; empty where the app has no body in it.
    static let names: [String] = Bundle.main.resourcePath.map { AvatarFilament.bodyControlNames(in: $0) } ?? []

    /// The movements he can be asked for (moves.txt, keyed in Blender by tools/body/moves.py): the renderer's names, and ours.
    static let gestures: [(index: Int, title: String, symbol: String, tip: String)] = {
        let ours: [String: (String, String, String)] = [
            "salla": ("El salla", "hand.wave", "Sağ eliyle selam verir."),
            "goster": ("İşaret et", "hand.point.up.left", "İşaret parmağıyla size doğru gösterir."),
            "omuz": ("Omuz silk", "person.fill.questionmark", "Omuzlarını kaldırır, avuçlarını açar."),
            "say": ("Parmakla say", "hand.raised.fingers.spread", "Birden beşe kadar parmaklarını tek tek açar."),
            "begen": ("Beğen", "hand.thumbsup", "Başparmağını kaldırır."),
            "tamam": ("Tamam", "checkmark.circle", "Başparmağı ile işaret parmağını birleştirir."),
            "dusun": ("Düşün", "brain.head.profile", "Elini çenesine götürür, parmağıyla hafifçe vurur."),
            "alkis": ("Alkışla", "hands.clap", "Ellerini çırpar."),
            "parmaklar": ("Parmak oynat", "hand.raised", "Her parmağını sırayla kapatıp açar, sonra tek tek başparmağına değdirir."),
        ]
        let names = Bundle.main.resourcePath.map { AvatarFilament.bodyGestureNames(in: $0) } ?? []
        return names.enumerated().compactMap { k, name in ours[name].map { (k, $0.0, $0.1, $0.2) } }
    }()

    private static let arm = [
        Control(name: "armForward", label: "Öne kaldır", tip: "Kol öne ve yukarı kalkar; eksi: arkaya."),
        Control(name: "armOut", label: "Yana aç", tip: "Kol yana ve yukarı açılır; eksi: gövdenin önüne kapanır."),
        Control(name: "armTurn", label: "Kolu döndür", tip: "Kol kendi ekseninde döner: yana açık ve dirsek bükülüyken artı eli yukarı, eksi aşağı getirir."),
        Control(name: "elbowBend", label: "Dirsek", tip: "Dirsek bükülür.", from: 0),
        Control(name: "shoulderUp", label: "Omuz yukarı", tip: "Omuz kalkar (omuz silkme); eksi: düşer."),
        Control(name: "shoulderForward", label: "Omuz öne", tip: "Omuz öne gelir; eksi: geriye çekilir."),
    ]
    private static let hand = [
        Control(name: "forearmTurn", label: "Avuç içi", tip: "Ön kol döner: artı avuç yukarı bakar, eksi aşağı."),
        Control(name: "wristBend", label: "Bilek bük", tip: "Bilek avuca doğru bükülür; eksi: elin sırtına doğru."),
        Control(name: "wristSide", label: "Bilek yana", tip: "Bilek serçe parmak ile başparmak yönünde oynar."),
    ]
    private static let leg = [
        Control(name: "legForward", label: "Öne kaldır", tip: "Bacak kalçadan öne kalkar; eksi: geriye."),
        Control(name: "legOut", label: "Yana aç", tip: "Bacak yana açılır; eksi: öteki bacağın önüne geçer."),
        Control(name: "legTurn", label: "Döndür", tip: "Bacak kendi ekseninde döner."),
        Control(name: "kneeBend", label: "Diz", tip: "Diz bükülür.", from: 0),
        Control(name: "footUp", label: "Ayak bileği", tip: "Ayağın ucu kalkar; eksi: topuk kalkar, parmak ucuna basar."),
        Control(name: "footRoll", label: "Bilek yana", tip: "Ayağın dış kenarı kalkar; eksi: iç kenarı."),
        Control(name: "toesUp", label: "Ayak parm.", tip: "Ayak parmakları yukarı kıvrılır; eksi: aşağı."),
    ]

    static func controls(_ part: BodyPart) -> [Control] {
        switch part {
        case .torso: [
            Control(name: "backBend", label: "Öne eğil", tip: "Bel ve sırt öne eğilir; eksi: geriye yaslanır."),
            Control(name: "backLean", label: "Yana eğil", tip: "Gövde yana eğilir."),
            Control(name: "backTurn", label: "Beli döndür", tip: "Gövde belden döner, ayaklar yerinde kalır."),
            Control(name: "hipsBend", label: "Kalça", tip: "Kalça öne devrilir; eksi: arkaya. Bacaklar da onunla gider."),
            Control(name: "hipsLean", label: "Kalça yana", tip: "Kalça yana yatar: artı sol kalçayı indirir, eksi sağ kalçayı."),
        ]
        case .whole: [
            Control(name: "hipsTurn", label: "Çevir", tip: "Kişi olduğu yerde döner; ±1 arkasını döndürür."),
            Control(name: "moveUp", label: "Yüksel", tip: "Beden yerden yükselir (zıplama), metre.", from: 0),
            Control(name: "moveLeft", label: "Yana git", tip: "Beden kendi soluna gider, eksi: sağına; 1 üç metredir."),
            Control(name: "moveForward", label: "Öne git", tip: "Beden öne gider, eksi: geriye; 1 üç metredir."),
        ]
        case .leftArm, .rightArm: arm
        case .leftHand, .rightHand: hand + Digit.allCases.flatMap { digit($0) }
        case .leftLeg, .rightLeg: leg
        }
    }

    /// The wrist and the palm, without the fingers.
    static var palm: [Control] { hand }

    /// A finger's joints: all together, then one by one.
    static func digit(_ d: Digit) -> [Control] {
        let n = d.rawValue
        guard d == .thumb else {
            return [
                Control(name: n + "Close", label: "Kapan", tip: "Parmak bütün boğumlarıyla kapanır; eksi: geriye gerilir."),
                Control(name: n + "Bend", label: "Kök boğum", tip: "Parmak yalnız elle birleştiği yerden bükülür; eksi: geriye."),
                Control(name: n + "Curl", label: "Uç boğumlar", tip: "Parmağın iki uç boğumu kıvrılır; eksi: dümdüz olur."),
                Control(name: n + "Side", label: "Yana aç", tip: "Parmak yanındakinden ayrılır; eksi: ona yaklaşır."),
            ]
        }
        return [
            Control(name: "thumbClose", label: "Kapan", tip: "Başparmak yumruğun üstüne kapanır; eksi: açılır."),
            Control(name: "thumbAcross", label: "Karşıya", tip: "Başparmak avucun önünden serçe parmağa doğru gider; eksi: elden uzaklaşır."),
            Control(name: "thumbForward", label: "Öne", tip: "Başparmak avucun önüne çıkar; eksi: elin yanına yatar."),
            Control(name: "thumbCurl", label: "Uç boğumlar", tip: "Başparmağın iki uç boğumu bükülür; eksi: gerilir."),
        ]
    }

    /// How a hand can be held, to start from. Only the fingers; names without the side.
    static let hands: [(title: String, symbol: String, weights: [String: Double])] = {
        func held(_ closed: [Digit], straight: [Digit], _ more: [String: Double]) -> [String: Double] {
            var w = more
            for d in closed { w[d.rawValue + "Close"] = 1 }
            for d in straight { w[d.rawValue + "Curl"] = -1; w[d.rawValue + "Bend"] = -0.35 }
            return w
        }
        return [
            ("Rahat", "hand.raised.slash", [:]),
            ("Açık", "hand.raised.fingers.spread", held([], straight: [.index, .middle, .ring, .little],
                                                      ["indexSide": 0.8, "ringSide": 0.6, "littleSide": 0.95, "thumbAcross": -0.8, "thumbCurl": -0.6])),
            ("Yumruk", "hand.raised.fill", held(Digit.allCases, straight: [], [:])),
            ("Bir", "hand.point.up", held([.thumb, .middle, .ring, .little], straight: [.index], [:])),
            ("İki", "hand.point.up.braille", held([.thumb, .ring, .little], straight: [.index, .middle], ["indexSide": 0.75, "middleSide": -0.4])),
            ("Üç", "hand.raised", held([.thumb, .little], straight: [.index, .middle, .ring], ["indexSide": 0.4, "ringSide": 0.35])),
            ("Beğen", "hand.thumbsup", held([.index, .middle, .ring, .little], straight: [], ["thumbAcross": -1, "thumbCurl": -1])),
            ("Tamam", "checkmark.circle", ["indexBend": 0.5, "indexCurl": 0.12, "middleCurl": -0.5, "ringCurl": -0.6, "littleCurl": -0.7, "ringBend": -0.1, "littleBend": -0.3,
                                           "thumbForward": 0.12, "thumbAcross": 0.14, "thumbCurl": 0.2]),
        ]
    }()

    /// Every control of a part with its side on: "elbowBend" → "elbowBendLeft".
    static func fullNames(_ part: BodyPart) -> [String] { controls(part).map { $0.name + (part.side ?? "") } }

    /// Ready weights to start from; every joint can be moved on from there.
    static let samples: [(title: String, symbol: String, weights: [String: Double])] = {
        func both(_ w: [String: Double]) -> [String: Double] {
            Dictionary(uniqueKeysWithValues: w.flatMap { [($0.key + "Left", $0.value), ($0.key + "Right", $0.value)] })
        }
        return [
            ("Kolları aç", "figure.arms.open", both(["armOut": 0.6])),
            ("Çömel", "figure.strengthtraining.functional", both(["legForward": 0.6, "kneeBend": 0.72, "footUp": 0.64, "armForward": 0.45]).merging(["backBend": 0.25]) { $1 }),
            ("Adım", "figure.walk", ["legForwardLeft": 0.26, "legForwardRight": -0.6, "kneeBendRight": 0.2, "kneeBendLeft": 0.05, "armForwardLeft": -0.5,
                                       "armForwardRight": 0.18, "elbowBendRight": 0.25, "elbowBendLeft": 0.1, "footUpRight": -0.42, "footUpLeft": 0.29]),
            ("Yukarı uzan", "figure.arms.open", both(["armForward": 0.97, "armOut": 0.06, "elbowBend": 0.05, "footUp": -0.45, "shoulderUp": 0.5]).merging(["backBend": -0.25]) { $1 }),
            ("Öne eğil", "figure.flexibility", both(["armForward": 0.45, "legForward": 0.31, "kneeBend": 0.06]).merging(["backBend": 0.75, "hipsBend": 0.7]) { $1 }),
            ("Tek ayak", "figure.yoga", ["legForwardLeft": 0.62, "kneeBendLeft": 0.62, "footUpLeft": -0.3, "armOutLeft": 0.55, "armOutRight": 0.55, "backLean": -0.06]),
        ]
    }()
}

/// The fingers.
enum Digit: String, CaseIterable, Identifiable {
    case thumb, index, middle, ring, little
    var id: String { rawValue }
    var title: String {
        switch self {
        case .thumb: "Başparmak"
        case .index: "İşaret parmağı"
        case .middle: "Orta parmak"
        case .ring: "Yüzük parmağı"
        case .little: "Serçe parmak"
        }
    }
}

/// The body moved joint by joint, as the face is by its blendshapes: a figure to pick a part on, that part's weights under
/// it, and a few poses to start from.
struct BodyCard: View {
    @ObservedObject var studio: StudioModel
    @State private var part = BodyPart.rightArm
    @State private var together = false
    @State private var digit: Digit? = .index          // the finger picked on the hand; none: the wrist

    var body: some View {
        Card(title: "Beden", symbol: "figure.stand") {
            Picker("Görünüm", selection: $studio.bodyView) {
                ForEach(BodyView.allCases) { Text($0.label).tag($0) }
            }
            .pickerStyle(.segmented).labelsHidden()
            if studio.bodyView == .off {
                Text("Yalnız kafa çiziliyor. Bir görünüm seçince kafa, varsayılan bedenin üzerinde gelir.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            } else {
                HStack(alignment: .top, spacing: 14) {
                    BodyFigure(picked: $part, together: together, moved: moved)
                        .frame(width: 118, height: 206)
                    beside
                }
                Divider()
                if part == .leftHand || part == .rightHand { hand } else {
                    VStack(spacing: 7) { ForEach(BodyGuide.controls(part), id: \.name) { row($0) } }
                }
                Divider()
                samples
                Divider()
                BodyMotionRows(motion: $studio.bodyMotion)
            }
        }
    }

    /// Beside the figure: the part picked, whether both sides move, and back to rest.
    private var beside: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(together ? part.pairTitle : part.title).font(.title3.weight(.semibold))
            Text("Oynatmak istediğiniz yeri şekilden seçin. Her eklemin yüzdeki blendshape'ler gibi kendi değeri var; 0 rahat duruş.")
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Toggle(isOn: $together) { TipLabel("İki yan birlikte", tip: "Açık: kol, el ve bacakta verilen değer iki yana birden gider.") }
                .font(.callout)
            Spacer(minLength: 0)
            Button { reset(names(of: part)) } label: { Label("Bu bölümü sıfırla", systemImage: "arrow.counterclockwise") }
                .controlSize(.small).disabled(names(of: part).allSatisfy { (studio.body[$0] ?? 0) == 0 })
            Button { studio.body = [:] } label: { Label("Hepsini sıfırla", systemImage: "figure.stand") }
                .controlSize(.small).disabled(moved.isEmpty)
        }
        .cardButtons()
        .frame(maxWidth: .infinity, maxHeight: 206, alignment: .topLeading)
    }

    /// A hand: its fingers picked on a drawing, the one picked moved joint by joint, and ways to hold it.
    private var hand: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .top, spacing: 14) {
                HandFigure(picked: $digit, left: part == .leftHand, closed: closed)
                    .frame(width: 118, height: 132)
                VStack(alignment: .leading, spacing: 5) {
                    Text(digit?.title ?? "Bilek ve avuç").font(.callout.weight(.semibold))
                    Text("Her parmak tek başına oynar. Çizimden bir parmak, bilek için avucu seçin.")
                        .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    Spacer(minLength: 0)
                    if let digit {
                        let mine = BodyGuide.digit(digit).flatMap { sides($0.name) }
                        Button { reset(mine) } label: { Label("Bu parmağı bırak", systemImage: "arrow.counterclockwise") }
                            .controlSize(.small).cardButtons().disabled(mine.allSatisfy { (studio.body[$0] ?? 0) == 0 })
                    }
                }
                .frame(maxWidth: .infinity, maxHeight: 132, alignment: .topLeading)
            }
            VStack(spacing: 7) {
                ForEach(digit.map(BodyGuide.digit) ?? BodyGuide.palm, id: \.name) { row($0) }
            }
            TipLabel("Elin duruşu", tip: "Beş parmağı bir duruşa getirir; sonra her parmağı ayrıca oynatabilirsiniz. Kolun yeri değişmez.").font(.callout.weight(.medium))
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 4), spacing: 6) {
                ForEach(BodyGuide.hands, id: \.title) { h in
                    SampleTile(title: h.title, symbol: h.symbol, picked: held == h.weights) { hold(h.weights) }
                }
            }
        }
    }

    private static let fingerNames = Digit.allCases.flatMap { BodyGuide.digit($0).map(\.name) }

    /// How the fingers of the hand picked are held now, without the side.
    private var held: [String: Double] {
        var now: [String: Double] = [:]
        for name in Self.fingerNames { if let v = studio.body[name + (part.side ?? "")], v != 0 { now[name] = v } }
        return now
    }

    private func hold(_ weights: [String: Double]) {
        var all = studio.body
        for name in Self.fingerNames { for full in sides(name) { all[full] = weights[name] } }
        studio.body = all
    }

    /// How far each finger is closed, for the drawing.
    private func closed(_ d: Digit) -> Double {
        func v(_ what: String) -> Double { studio.body[d.rawValue + what + (part.side ?? "")] ?? 0 }
        let bent = d == .thumb ? v("Close") + 0.5 * v("Across") + 0.4 * v("Curl") : v("Close") + 0.45 * v("Bend") + 0.5 * v("Curl")
        return min(max(bent, 0), 1)
    }

    private var samples: some View {
        VStack(alignment: .leading, spacing: 6) {
            TipLabel("Örnek duruşlar", tip: "Değerleri bir duruşa getirir; sonra her eklemi ayrıca oynatabilirsiniz.").font(.callout.weight(.medium))
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 3), spacing: 6) {
                ForEach(BodyGuide.samples, id: \.title) { s in
                    SampleTile(title: s.title, symbol: s.symbol, picked: studio.body.filter { $0.value != 0 } == s.weights) { studio.body = s.weights }
                }
            }
        }
    }

    private func row(_ c: BodyGuide.Control) -> some View {
        let value = weight(c.name)
        return SliderRow(label: c.label, value: value, range: c.from...1, shown: Self.number(value.wrappedValue),
                         tip: c.tip + "\n" + c.name + (part.side ?? ""))
    }

    private static func number(_ v: Double) -> String { String(format: "%.2f", abs(v) < 0.005 ? 0 : v) }

    /// A control of the part picked; with both sides together, set on the two.
    private func weight(_ name: String) -> Binding<Double> {
        Binding(get: { studio.body[name + (part.side ?? "")] ?? 0 },
                set: { value in
                    var all = studio.body
                    // Near its middle a slider rests at 0: by hand it stopped a hair beside it.
                    for full in sides(name) { all[full] = abs(value) < 0.025 ? 0 : value }
                    studio.body = all
                })
    }

    private func sides(_ name: String) -> [String] {
        guard let side = part.side else { return [name] }
        return together ? [name + "Left", name + "Right"] : [name + side]
    }

    private func names(of part: BodyPart) -> [String] { BodyGuide.controls(part).flatMap { sides($0.name) } }

    private func reset(_ names: [String]) {
        var all = studio.body
        for name in names { all[name] = nil }
        studio.body = all
    }

    /// The parts with a weight that is not 0.
    private var moved: Set<BodyPart> {
        Set(BodyPart.allCases.filter { p in BodyGuide.fullNames(p).contains { abs(studio.body[$0] ?? 0) > 0.004 } })
    }
}

/// What he does by himself: standing alive, talking with his hands, gestures, walking about the room and jumping. The
/// movements work through the same joints: whatever the sliders and poses set is added to them, so he can wave while he walks.
private struct BodyMotionRows: View {
    private static let keyTip = " Klavyeyle siz de gezdirebilirsiniz: W A S D yön, ⇧ hızlı, boşluk zıplama."
    @Binding var motion: BodyMotionInputs

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            TipLabel("Hareketler", tip: "Yürüyüş, durma ve konuşma gerçek insanların kaydından, jestler Blender'da elle; hepsi aynı eklem değerleriyle oynar, kartta verdiğiniz değerler üstüne eklenir. Kayıtlar bedene uyarlandı. Yürüyüş: 100STYLE Dataset, Ian Mason (CC BY 4.0). Durma ve konuşma: BEAT, Haiyang Liu ve diğerleri (Apache 2.0).")
                .font(.callout.weight(.medium))
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 3), spacing: 6) {
                ForEach(BodyGuide.gestures, id: \.index) { g in
                    SampleTile(title: g.title, symbol: g.symbol, picked: false) { motion.gesture = g.index; motion.gestures += 1 }
                        .help(g.tip)
                }
            }
            #if os(macOS)                               // (on the phone he stays where he is: there the camera goes round him)
            HStack(spacing: 6) {
                Button { motion.walks.toggle() } label: {
                    Label(motion.walks ? "Dur" : "Yürü", systemImage: motion.walks ? "stop.fill" : "figure.walk").frame(maxWidth: .infinity)
                }
                .help(motion.walks ? "Durur ve size döner." : "Sahnede kendi kendine dolaşır; kamera onu izler." + Self.keyTip)
                Button { motion.jumps += 1 } label: { Label("Zıpla", systemImage: "figure.jumprope").frame(maxWidth: .infinity) }
                    .help("Bir kez zıplar; yürüyorsa durup zıplar, sonra yürümeye devam eder." + Self.keyTip)
                Button { motion.homes += 1 } label: { Label("Ortaya dön", systemImage: "scope").frame(maxWidth: .infinity) }
                    .help("Başladığı yere yürür ve size döner.").disabled(motion.walks)
            }
            .controlSize(.small).lineLimit(1)
            .cardButtons()
            #endif
            Toggle(isOn: $motion.alive) { TipLabel("Canlı dursun", tip: "Dururken nefes alır, ağırlığını bir bacağından ötekine verir, etrafına bakar, parmakları kıpırdar. Kapalı: kıpırdamadan durur.") }
                .font(.callout)
            Toggle(isOn: $motion.handsTalk) { TipLabel("Konuşurken ellerini kullansın", tip: "Ses çalarken elleri ve gövdesi söze eşlik eder.") }
                .font(.callout)
            #if os(macOS)
            SliderRow(label: "Hız", value: $motion.speed, range: 0.5...1.8, shown: String(format: "%.1f m/sn", motion.speed), tip: "Yürüyüşün hızı, saniyede metre.")
            SliderRow(label: "Adım boyu", value: $motion.step, range: 0.7...1.3, shown: String(format: "%%%.0f", motion.step * 100),
                      tip: "O hızdaki alışılmış adıma göre: kısa adım sık, uzun adım seyrek basar.")
            SliderRow(label: "Zıplama", value: $motion.jumpHeight, range: 0.1...0.5, shown: String(format: "%.0f cm", motion.jumpHeight * 100), tip: "Zıplamanın yüksekliği.")
            #endif
        }
    }
}

/// The hand picked, its palm to us and the fingers up; a finger that is closed is drawn shorter. A click picks a finger, or
/// the palm for the wrist.
private struct HandFigure: View {
    @Binding var picked: Digit?
    let left: Bool
    let closed: (Digit) -> Double
    @State private var over: Digit?

    /// Where each finger starts, how long it is and how it leans, for the person's right hand, on a 118 x 132 field.
    private static let shapes: [(digit: Digit, x: CGFloat, y: CGFloat, length: CGFloat, width: CGFloat, tilt: Double)] = [
        (.little, 28, 73, 40, 13, -16), (.ring, 43, 67, 52, 14, -6), (.middle, 59, 65, 58, 14, 1), (.index, 75, 68, 52, 14, 8), (.thumb, 84, 101, 46, 16, 48),
    ]

    var body: some View {
        ZStack(alignment: .topLeading) {
            RoundedRectangle(cornerRadius: 17, style: .continuous)
                .fill(picked == nil ? Theme.accent : Color.secondary.opacity(0.28))
                .frame(width: 66, height: 62)
                .contentShape(Rectangle())
                .onTapGesture { picked = nil }
                .position(x: 53, y: 98)
                .help("Bilek ve avuç")
                .accessibilityLabel("Bilek ve avuç").accessibilityAddTraits(.isButton)
            ForEach(Self.shapes, id: \.digit) { s in
                let shut = closed(s.digit), length = s.length * (1 - 0.55 * shut)
                Capsule(style: .continuous)
                    .fill(picked == s.digit ? Theme.accent : Color.secondary.opacity(over == s.digit ? 0.55 : 0.36))
                    .overlay(alignment: .bottom) {
                        if shut > 0.02 { Circle().fill(Theme.warn).frame(width: 6, height: 6).padding(.bottom, 5) }
                    }
                    .frame(width: s.width, height: length)
                    .contentShape(Rectangle())
                    .rotationEffect(.degrees(s.tilt), anchor: .bottom)
                    .onTapGesture { picked = s.digit }
                    .onHover { inside in over = inside ? s.digit : (over == s.digit ? nil : over) }
                    .help(s.digit.title)
                    .accessibilityElement().accessibilityLabel(s.digit.title)
                    .accessibilityAddTraits(picked == s.digit ? [.isButton, .isSelected] : .isButton)
                    .accessibilityAction { picked = s.digit }
                    .position(x: s.x, y: s.y - length / 2)
            }
        }
        .frame(width: 118, height: 132)
        .scaleEffect(x: left ? -1 : 1)
        .animation(.easeOut(duration: 0.12), value: picked)
    }
}

/// A standing figure facing us (the person's left is on the right) whose parts are picked by a click; a dot marks the
/// parts that are moved.
private struct BodyFigure: View {
    @Binding var picked: BodyPart
    let together: Bool
    let moved: Set<BodyPart>
    @State private var over: BodyPart?

    /// Each part's shape on a 118 x 206 field: centre, size, corner, tilt in degrees.
    private static let shapes: [(part: BodyPart, x: CGFloat, y: CGFloat, w: CGFloat, h: CGFloat, tilt: Double)] = [
        (.whole, 59, 196, 92, 15, 0),
        (.rightLeg, 48, 145, 19, 88, 3), (.leftLeg, 70, 145, 19, 88, -3),
        (.rightArm, 26, 72, 15, 58, 12), (.leftArm, 92, 72, 15, 58, -12),
        (.rightHand, 17, 113, 16, 20, 10), (.leftHand, 101, 113, 16, 20, -10),
        (.torso, 59, 71, 42, 62, 0),
    ]

    var body: some View {
        ZStack {
            Circle().fill(Color.secondary.opacity(0.25)).frame(width: 27, height: 27).position(x: 59, y: 21)
            ForEach(Self.shapes, id: \.part) { s in
                let on = isPicked(s.part)
                RoundedRectangle(cornerRadius: s.part == .torso ? 13 : min(s.w, s.h) / 2, style: .continuous)
                    .fill(on ? Theme.accent : Color.secondary.opacity(over == s.part ? 0.5 : 0.28))
                    .overlay(alignment: s.part == .whole ? .trailing : .top) {
                        if moved.contains(s.part) {
                            Circle().fill(Theme.warn).frame(width: 7, height: 7).overlay(Circle().strokeBorder(.white.opacity(0.8), lineWidth: 1)).padding(4)
                        }
                    }
                    .overlay {
                        if s.part == .whole {
                            Image(systemName: "arrow.left.and.right").font(.system(size: 9, weight: .bold)).foregroundStyle(on ? .white : .secondary)
                        }
                    }
                    .frame(width: s.w, height: s.h)
                    .contentShape(Rectangle())
                    .rotationEffect(.degrees(s.tilt))
                    .onTapGesture { picked = s.part }
                    .onHover { inside in over = inside ? s.part : (over == s.part ? nil : over) }
                    .help(s.part.title)
                    .accessibilityElement()
                    .accessibilityLabel(s.part.title)
                    .accessibilityAddTraits(on ? [.isButton, .isSelected] : .isButton)
                    .accessibilityAction { picked = s.part }
                    .position(x: s.x, y: s.y)
            }
        }
        .frame(width: 118, height: 206)
        .animation(.easeOut(duration: 0.12), value: picked)
    }

    private func isPicked(_ p: BodyPart) -> Bool {
        p == picked || (together && p.side != nil && p.pairTitle == picked.pairTitle)
    }
}

/// One pose to start from.
private struct SampleTile: View {
    let title: String
    let symbol: String
    let picked: Bool
    let pick: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: pick) {
            VStack(spacing: 4) {
                Image(systemName: symbol).font(.system(size: 16, weight: .medium)).foregroundStyle(picked ? Theme.accent : .secondary).frame(height: 20)
                Text(title).font(.caption2.weight(picked ? .semibold : .regular)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 7)
            .background(RoundedRectangle(cornerRadius: 9).fill(picked ? Theme.accent.opacity(0.18) : hovering ? Color.primary.opacity(0.06) : .clear))
            .overlay(RoundedRectangle(cornerRadius: 9).strokeBorder(picked ? Theme.accent : Color.secondary.opacity(0.25), lineWidth: picked ? 1.5 : 1))
            .contentShape(RoundedRectangle(cornerRadius: 9))
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
    }
}
