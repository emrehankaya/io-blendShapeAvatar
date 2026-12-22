import SwiftUI

/// The speech: which network and which code turn sound into the face's movement, and the clips to play.
struct SpeechCard: View {
    @ObservedObject var speech: SpeechModel
    let openFile: () -> Void

    var body: some View {
        Card(title: "Konuşma", symbol: "waveform") {
            Picker("Ağ", selection: $speech.network) {
                ForEach(SpeechModel.Network.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented).labelsHidden()
            Picker("Model", selection: $speech.engine) {
                ForEach(SpeechModel.Engine.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented).labelsHidden()
            .disabled(speech.network == .previous)
            Text(speech.network.note + " · " + speech.engine.note).font(.caption).foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            VStack(spacing: 2) {
                ForEach(speech.clips) { clip in
                    ClipRow(clip: clip, playing: speech.playing == clip.id, preparing: speech.preparing == clip.id) {
                        speech.playing == clip.id ? speech.stop() : speech.play(clip)
                    }
                }
            }
            HStack {
                Button(action: openFile) { Label("Ses dosyası aç…", systemImage: "folder") }
                Spacer()
                if let timing = speech.lastTiming { Text(timing).font(.caption2).foregroundStyle(.secondary) }
            }
            .cardButtons()
            #if os(iOS)
            Toggle(isOn: $speech.streamed) {
                TipLabel("Parça parça gelsin (akış)", tip: "Ses, bir ses servisinden gelir gibi onda bir saniyelik parçalarla verilir; avatar gerisi yoldayken konuşmaya başlar. Yeni ağla ve ortak C++ ile çalışır.")
            }
            #endif
            if let problem = speech.problem { Text(problem).font(.caption).foregroundStyle(.red) }
        }
    }
}

struct ClipRow: View {
    let clip: SpeechModel.Clip
    let playing: Bool
    let preparing: Bool
    let action: () -> Void
    #if os(iOS)
    private let rowPadding: CGFloat = 11             // a finger's height
    #else
    private let rowPadding: CGFloat = 5
    #endif

    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Group {
                    if preparing { ProgressView().controlSize(.small) } else {
                        Image(systemName: playing ? "stop.circle.fill" : "play.circle.fill")
                            .foregroundStyle(playing ? Theme.warn : Theme.accent)
                    }
                }
                .frame(width: 18)
                Text(clip.id).lineLimit(1)
                Spacer()
                Text(Format.clock(clip.seconds)).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
            }
            .padding(.vertical, rowPadding).padding(.horizontal, 8)
            .background(RoundedRectangle(cornerRadius: 7).fill(playing ? Theme.accent.opacity(0.15) : .clear))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}
