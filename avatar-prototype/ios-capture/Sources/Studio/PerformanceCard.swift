import SwiftUI

/// What the avatar costs right now, from the system's own figures for the process (PerformanceModel), and how it is drawn.
struct PerformanceCard: View {
    @ObservedObject var performance: PerformanceModel
    @ObservedObject var speech: SpeechModel
    /// Measurements a second while the live camera follows a face, else nil.
    let liveRate: Double?

    #if os(macOS)
    private static let note = "Sistemin süreç başına okuduğu değerler, Etkinlik Monitörü'ndeki gibi: bellek fiziksel ayak izi (GPU belleği dahil), işlemci bir çekirdeğin yüzdesi. Saniyede bir güncellenir."
    #else
    private static let note = "Sistemin bu uygulama için tuttuğu değerler: bellek fiziksel ayak izi (GPU belleği dahil), işlemci bir çekirdeğin yüzdesi. Saniyede bir güncellenir."
    #endif

    var body: some View {
        Card(title: "Performans", symbol: "gauge.with.dots.needle.33percent") {
            VStack(alignment: .leading, spacing: 6) {
                heading("UYGULAMA VE ÇİZİCİ")
                MetricRow(label: "Bellek", value: PerformanceModel.megabytes(performance.app.memory))
                Sparkline(values: performance.appHistory)
                MetricRow(label: "İşlemci", value: String(format: "%.0f%%", performance.app.cpu), detail: "bir çekirdeğin")
            }
            Divider()
            VStack(alignment: .leading, spacing: 6) {
                heading("ÇİZİM")
                MetricRow(label: "Kare hızı", value: String(format: "%.0f kare/sn", performance.frames.fps),
                          tint: performance.frames.fps >= 30 || performance.frames.fps == 0 ? .primary : Theme.warn)
                Sparkline(values: performance.fpsHistory, tint: Theme.good)
                MetricRow(label: "Kare başına işlemci", value: String(format: "%.1f ms", performance.frames.stepMS))
                MetricRow(label: "İstekten GPU'nun bitirmesine", value: performance.frames.gpuMS > 0 ? String(format: "%.1f ms", performance.frames.gpuMS) : "—")
            }
            if liveRate != nil || !performance.others.isEmpty {
                Divider()
                VStack(alignment: .leading, spacing: 6) {
                    heading("YANINDA ÇALIŞANLAR")
                    ForEach(performance.others) { row in
                        MetricRow(label: row.id, value: PerformanceModel.megabytes(row.usage.memory),
                                  detail: String(format: "%.0f%%", row.usage.cpu) + (row.usage.processes > 1 ? " · \(row.usage.processes) süreç" : ""))
                    }
                    if let liveRate { MetricRow(label: "Yüz ölçümü", value: String(format: "%.0f /sn", liveRate)) }
                }
            }
            if let timing = speech.lastTiming {
                Divider()
                VStack(alignment: .leading, spacing: 6) {
                    heading("SON KONUŞMA KLİBİ (\(Self.capitals(speech.network.rawValue)), \(Self.capitals(speech.engine.rawValue)))")
                    Text(timing).font(.callout.monospacedDigit())
                }
            }
            Text(Self.note).font(.caption2).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        }
    }

    private func heading(_ text: String) -> some View {
        Text(text).font(.caption2.weight(.semibold)).foregroundStyle(.secondary).lineLimit(1)
    }

    private static func capitals(_ text: String) -> String { text.uppercased(with: Locale(identifier: "tr_TR")) }
}
