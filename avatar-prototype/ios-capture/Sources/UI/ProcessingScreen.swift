import SwiftUI
import UIKit

/// Runs the on-device pipeline on a capture session and keeps track of where it is.
@MainActor
final class ProcessingModel: ObservableObject {
    enum Phase: Equatable {
        case running
        case done(URL)
        case failed(title: String, body: String, detail: String)
    }

    @Published private(set) var phase: Phase = .running
    @Published private(set) var current: AvatarPipeline.Step = .photos
    @Published private(set) var steps: [AvatarPipeline.Step] = []
    @Published private(set) var videoFraction = 0.0          // how much of the video has been gone through
    @Published private(set) var durations: [AvatarPipeline.Step: Double] = [:]      // finished steps
    @Published private(set) var began = Date()
    @Published private(set) var stepBegan = Date()
    @Published private(set) var totalSeconds = 0.0
    private var running = false
    private var videoSeconds = 0.0
    private var shotCount = 3                   // photos in the session: the usual timings go by it

    func run(session: URL) {
        guard !running else { return }
        running = true
        phase = .running
        steps = AvatarPipeline.Step.of(session)
        current = steps[0]
        videoFraction = 0
        videoSeconds = FilmInfo.load(session)?.seconds ?? 0
        durations = [:]
        began = Date()
        stepBegan = began
        shotCount = ((try? FileManager.default.contentsOfDirectory(at: session, includingPropertiesForKeys: nil)) ?? [])
            .filter { $0.pathExtension.lowercased() == "jpg" }.count
        if videoSeconds > 0 { shotCount = 3 }
        let original = FilmInfo.load(session)?.original
        Task.detached(priority: .userInitiated) { [weak self] in
            let result: Result<AvatarPipeline.Outcome, Error>
            do {
                let outcome = try AvatarPipeline.run(folder: session, videoProgress: { share in Task { @MainActor in self?.videoFraction = share } }) { step in
                    Task { @MainActor in self?.enter(step) }
                }
                // The avatar's own small picture for the list of avatars (not fatal if it cannot be drawn).
                if let avatar = outcome.avatarFolder {
                    try? AvatarScene.writeThumbnail(avatarFolder: avatar)
                    MakingTimings(started: nil, video: original, done: true, seconds: outcome.stages.reduce(0) { $0 + $1.seconds },
                                  steps: outcome.stages.enumerated().map { .init(step: $0.offset + 1, what: $0.element.name, seconds: $0.element.seconds) },
                                  tasks: []).save(session)
                }
                result = .success(outcome)
            } catch {
                result = .failure(error)
            }
            await self?.finish(result)
        }
    }

    private func enter(_ step: AvatarPipeline.Step) {
        guard phase == .running, steps.contains(step), step.rawValue > current.rawValue else { return }
        let now = Date()
        durations[current] = now.timeIntervalSince(stepBegan)
        current = step
        stepBegan = now
    }

    private func finish(_ result: Result<AvatarPipeline.Outcome, Error>) {
        running = false
        let now = Date()
        totalSeconds = now.timeIntervalSince(began)
        switch result {
        case .success(let outcome):
            guard let avatar = outcome.avatarFolder else {
                phase = .failed(title: "Avatar oluşturulamadı", body: "Avatar dosyaları yazılamadı. Yeniden deneyin.", detail: "")
                return
            }
            durations[current] = now.timeIntervalSince(stepBegan)
            phase = .done(avatar)
        case .failure(let error):
            let detail = error.localizedDescription
            let video = videoSeconds > 0
            if video, detail.contains("yan görünüm") {
                phase = .failed(title: "Yandan görünüm yok", body: "Videoda başınız yeterince yana dönmüyor. Başınızı iki yana da kulaklarınız görünene kadar çevirerek yeniden çekin.", detail: detail)
            } else if video, detail.contains("yüz bulunamadı") {
                phase = .failed(title: "Yüz bulunamadı", body: "Videoda yüzünüz önden seçilemedi. Işığın yüzünüze düştüğünden emin olup yeniden çekin.", detail: detail)
            } else if detail.contains("yüz bulunamadı") {
                phase = .failed(title: "Yüz bulunamadı",
                                body: "Fotoğraflardan birinde yüzünüz seçilemedi. Işığın yüzünüze düştüğünden emin olup yeniden çekin.", detail: detail)
            } else if detail.contains("En az iki çekim") {
                phase = .failed(title: "Fotoğraf eksik", body: "Avatar için en az iki fotoğraf gerekir. Çekimi yeniden yapın.", detail: detail)
            } else {
                phase = .failed(title: "Avatar oluşturulamadı", body: "Bir adım tamamlanamadı. Yeniden deneyebilir ya da çekimi yenileyebilirsiniz.", detail: detail)
            }
        }
    }

    /// 0...1 for the progress bar: finished steps count in full, the running one by the time it has had.
    func fraction(at now: Date) -> Double {
        if case .done = phase { return 1 }
        let total = steps.reduce(0) { $0 + expected($1) }
        var have = 0.0
        for step in steps where step.rawValue < current.rawValue { have += expected(step) }
        have += min(current == .video ? videoFraction * expected(current) : now.timeIntervalSince(stepBegan), expected(current) * 0.95)
        return min(have / total, 0.99)
    }

    private func expected(_ step: AvatarPipeline.Step) -> Double { step.expectedSeconds(shots: shotCount, video: videoSeconds) }

    /// Seconds still to go, as far as the usual timings tell; nil when the run is past them.
    func remaining(at now: Date) -> Double? {
        // The video's step goes by how much of it is done and how long that took.
        let spent = now.timeIntervalSince(stepBegan)
        var left = current == .video && videoFraction > 0.08 ? spent * (1 - videoFraction) / videoFraction : max(expected(current) - spent, 0)
        for step in steps where step.rawValue > current.rawValue { left += expected(step) }
        return left > 0.5 ? left : nil
    }
}

/// From the video (or the photos of an older capture) to the avatar: what is being done, how far along it is, and what went wrong if it did.
struct ProcessingScreen: View {
    let session: URL
    let onDone: (URL) -> Void
    let onRetake: () -> Void
    let onClose: () -> Void

    @StateObject private var model = ProcessingModel()
    @State private var showDetail = false
    /// The session already had an avatar when this screen opened: it is being made again from the same photos.
    @State private var again = false

    private var film: FilmInfo? { FilmInfo.load(session) }

    private var photos: [URL] {
        ((try? FileManager.default.contentsOfDirectory(at: session, includingPropertiesForKeys: nil)) ?? [])
            .filter { $0.pathExtension.lowercased() == "jpg" }
            .sorted { $0.lastPathComponent < $1.lastPathComponent }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            VStack(alignment: .leading, spacing: 6) {
                Text(title).font(.title2.weight(.semibold))
                Text(subtitle).font(.subheadline).foregroundStyle(.secondary)
            }
            .padding(.top, 28)

            // The frames chosen from the video, once they are: until then the video's first picture.
            let choosing = film != nil && model.current == .video && model.phase == .running
            HStack(spacing: 8) {
                ForEach(choosing ? [FilmInfo.folder(session).appendingPathComponent("poster.jpg")] : Array(photos.prefix(5)), id: \.self) { url in
                    PhotoThumbnail(url: url)
                        .aspectRatio(3.0 / 4.0, contentMode: .fit)
                        .clipShape(RoundedRectangle(cornerRadius: Theme.smallCorner, style: .continuous))
                }
            }
            .frame(maxHeight: 150)
            .padding(.top, 20)

            if case .failed(_, _, let detail) = model.phase {
                failure(detail: detail)
            } else {
                progress
                stepList
            }
            Spacer(minLength: 0)
            footer
        }
        .padding(.horizontal, Theme.gutter)
        .padding(.bottom, 16)
        .toolbar(.hidden, for: .navigationBar)
        .onAppear {
            UIApplication.shared.isIdleTimerDisabled = true
            again = FileManager.default.fileExists(atPath: session.appendingPathComponent("avatar/avatar.job").path)
            print("PROCESSING \(session.lastPathComponent): \(again ? "again, from the same capture" : "first time")")
            model.run(session: session)
        }
        .onDisappear { UIApplication.shared.isIdleTimerDisabled = false }
        .onChange(of: model.phase) { _, phase in
            switch phase {
            case .done(let avatar):
                print("PROCESSING done in \(String(format: "%.1f", model.totalSeconds)) s")
                UINotificationFeedbackGenerator().notificationOccurred(.success)
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.7) { onDone(avatar) }
            case .failed:
                UINotificationFeedbackGenerator().notificationOccurred(.error)
            case .running:
                break
            }
        }
    }

    private var title: String {
        switch model.phase {
        case .running: return again ? "Avatarınız yeniden oluşturuluyor" : "Avatarınız oluşturuluyor"
        case .done: return "Avatarınız hazır"
        case .failed(let title, _, _): return title
        }
    }

    private var subtitle: String {
        switch model.phase {
        case .running: return again ? "Aynı \(film != nil ? "videodan" : "fotoğraflardan"), bu telefonda. Bitince eskisinin yerini alır."
                                    : "Her şey bu telefonda yapılıyor; \(film != nil ? "videonuz" : "fotoğraflarınız") telefondan çıkmaz."
        case .done: return "\(Format.seconds(model.totalSeconds)) sürdü."
        case .failed(_, let body, _): return body
        }
    }

    private var progress: some View {
        TimelineView(.animation(minimumInterval: 0.1, paused: model.phase != .running)) { timeline in
            VStack(spacing: 6) {
                ProgressView(value: model.fraction(at: timeline.date))
                    .tint(.primary)
                HStack {
                    Text(Format.seconds(model.phase == .running ? timeline.date.timeIntervalSince(model.began) : model.totalSeconds))
                    Spacer()
                    if model.phase == .running {
                        Text(model.remaining(at: timeline.date).map { "yaklaşık \(Int($0.rounded(.up))) sn kaldı" } ?? "Az kaldı…")
                    }
                }
                .font(.footnote.monospacedDigit())
                .foregroundStyle(.secondary)
            }
        }
        .padding(.top, 24)
    }

    private var stepList: some View {
        VStack(spacing: 0) {
            ForEach(model.steps, id: \.rawValue) { step in
                let finished = model.durations[step]
                let active = model.phase == .running && step == model.current
                HStack(spacing: 12) {
                    Group {
                        if finished != nil {
                            Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.good)
                        } else if active {
                            ProgressView().controlSize(.small)
                        } else {
                            Image(systemName: "circle").foregroundStyle(.tertiary)
                        }
                    }
                    .frame(width: 22)
                    Text(finished != nil ? step.doneTitle : step.title)
                        .font(active ? .body.weight(.medium) : .body)
                        .foregroundStyle(finished != nil || active ? .primary : .secondary)
                    Spacer()
                    if let finished {
                        Text(Format.seconds(finished)).font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                    }
                }
                .padding(.vertical, 9)
            }
        }
        .padding(.top, 14)
        .animation(.easeInOut(duration: 0.2), value: model.current)
    }

    private func failure(detail: String) -> some View {
        VStack(alignment: .leading, spacing: 12) {
            Label("Bu çekimden avatar çıkarılamadı", systemImage: "exclamationmark.triangle")
                .font(.subheadline.weight(.medium))
                .foregroundStyle(.orange)
            if !detail.isEmpty {
                DisclosureGroup("Ayrıntı", isExpanded: $showDetail) {
                    Text(detail)
                        .font(.footnote.monospaced())
                        .foregroundStyle(.secondary)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(.top, 6)
                }
                .font(.footnote)
                .tint(.secondary)
            }
        }
        .padding(.top, 24)
    }

    @ViewBuilder private var footer: some View {
        if case .failed = model.phase {
            VStack(spacing: 10) {
                Button { onRetake() } label: { Label("Yeni video", systemImage: "video") }
                    .buttonStyle(PrimaryButtonStyle())
                Button(film != nil ? "Aynı videoyla yeniden dene" : "Aynı fotoğraflarla yeniden dene") { model.run(session: session) }
                    .buttonStyle(SecondaryButtonStyle())
                Button("Ana ekrana dön") { onClose() }
                    .font(.body)
                    .padding(.top, 4)
            }
            .frame(maxWidth: .infinity)
        }
    }
}
