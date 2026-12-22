import SwiftUI

/// How long making an avatar took: the five steps and every tool in them, in the order they ran. Kept with the avatar by
/// tools/mac_make_avatar.py (timings.json); while an avatar is being made MakeAvatarJob fills the same from what the tool says.
struct MakingTimings: Codable, Equatable {
    struct Step: Codable, Equatable { let step: Int; let what: String; var seconds: Double? }
    /// began: seconds after the making's start (not kept at first, when the tools still ran one after the other).
    struct Tool: Codable, Equatable { let step: Int; let tool: String; let what: String; var began: Double?; var seconds: Double?; var ok: Bool }
    var started: String?
    var video: String?
    var done: Bool
    var seconds: Double
    var steps: [Step]
    var tasks: [Tool]

    /// nil for an avatar made before the times were kept.
    static func load(_ item: URL) -> MakingTimings? {
        (try? Data(contentsOf: item.appendingPathComponent("timings.json"))).flatMap { try? JSONDecoder().decode(MakingTimings.self, from: $0) }
    }

    func save(_ item: URL) {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .withoutEscapingSlashes]
        try? encoder.encode(self).write(to: item.appendingPathComponent("timings.json"), options: .atomic)
    }

    /// The table as text, for pasting into a report.
    func text(name: String) -> String {
        var lines = ["\(name): \(Format.duration(seconds))" + (done ? "" : " (bitmedi)")]
        for step in steps {
            lines.append("\(step.step). \(step.what): \(step.seconds.map(Format.duration) ?? "–")")
            lines += tasks.filter { $0.step == step.step }.map { "   - \($0.what) [\($0.tool)]: \($0.seconds.map(Format.duration) ?? "–")" + ($0.ok ? "" : " (olmadı)") }
        }
        return lines.joined(separator: "\n")
    }
}

extension Format {
    /// "3,4 sn", "42 sn", "2 dk 13 sn".
    static func duration(_ seconds: Double) -> String {
        if seconds < 9.95 { return String(format: "%.1f sn", max(seconds, 0)).replacingOccurrences(of: ".", with: ",") }
        let s = Int(seconds.rounded())
        return s < 60 ? "\(s) sn" : "\(s / 60) dk \(String(format: "%02d", s % 60)) sn"
    }
}

/// One tool's line under its step: what it did, the tool's name, when it started, how long it took. (No share of the whole: it
/// was read as how far the tool had come, and tools that run at the same time do not share the whole out, 16 Dec 2026.)
struct ToolTimeRow: View {
    let tool: MakingTimings.Tool
    let seconds: Double              // so far, while it runs

    var body: some View {
        HStack(spacing: 8) {
            Group {
                if tool.seconds == nil { ProgressView().controlSize(.mini) } else if !tool.ok {
                    Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(Theme.warn).help("Bu araç sonuç vermedi; üretim tek modelle sürdü.")
                } else { Image(systemName: "checkmark").font(.system(size: 9, weight: .bold)).foregroundStyle(Theme.good) }
            }
            .frame(width: 14)
            VStack(alignment: .leading, spacing: 1) {
                Text(tool.what).font(.callout).lineLimit(1)
                Text(tool.tool).font(.caption2.monospaced()).foregroundStyle(.tertiary).lineLimit(1)
            }
            Spacer(minLength: 6)
            if let began = tool.began { Text("başlangıç " + Format.clock(began)).foregroundStyle(.tertiary).lineLimit(1).fixedSize() }
            Text(Format.duration(seconds)).frame(width: 70, alignment: .trailing)
        }
        .font(.caption.monospacedDigit())
        .help("\(tool.what): \(Format.duration(seconds)) (\(tool.tool))")
    }
}

/// The steps and their tools, of a making that is over.
struct MakingTimesTable: View {
    let timings: MakingTimings

    var body: some View {
        VStack(alignment: .leading, spacing: 7) {
            ForEach(timings.steps, id: \.step) { step in
                HStack {
                    Text(step.what)
                    Spacer()
                    Text(step.seconds.map(Format.duration) ?? "–").monospacedDigit()
                }
                .font(.callout.weight(.semibold)).padding(.top, step.step == timings.steps.first?.step ? 0 : 6)
                ForEach(Array(timings.tasks.enumerated()).filter { $0.element.step == step.step }, id: \.offset) { _, tool in
                    ToolTimeRow(tool: tool, seconds: tool.seconds ?? 0)
                }
            }
        }
    }
}

struct CopyTimes: View {
    let name: String
    let timings: MakingTimings
    @State private var copied = false

    var body: some View {
        Button {
            Clipboard.copy(timings.text(name: name))
            copied = true
        } label: { Label(copied ? "Kopyalandı" : "Süreleri kopyala", systemImage: copied ? "checkmark" : "doc.on.doc") }
        .controlSize(.small)
    }
}
