import SwiftUI
import UniformTypeIdentifiers

/// A new avatar from a video: the video in, the steps of the project's tools while they run, the avatar out.
struct MakeAvatarView: View {
    @ObservedObject var library: AvatarLibrary
    @ObservedObject var maker: Maker
    @State private var video: URL?
    @State private var name = ""
    @State private var choosing = false
    @State private var dropping = false

    var body: some View {
        Group {
            if let job = maker.job {
                JobView(job: job, library: library, maker: maker)
            } else {
                chooser
            }
        }
        .navigationTitle("Videodan yeni avatar")
        .toolbar {
            ToolbarItem(placement: .cancellationAction) {
                Button("Kapat") { maker.showing = false }
            }
        }
    }

    private var chooser: some View {
        HStack(alignment: .top, spacing: 28) {
            VStack(spacing: 18) {
                ZStack {
                    RoundedRectangle(cornerRadius: 18)
                        .strokeBorder(style: StrokeStyle(lineWidth: 2, dash: [8, 6]))
                        .foregroundStyle(dropping ? Theme.accent : Color.secondary.opacity(0.5))
                        .background(RoundedRectangle(cornerRadius: 18).fill(dropping ? Theme.accent.opacity(0.08) : Color.clear))
                    VStack(spacing: 12) {
                        Image(systemName: video == nil ? "film.stack" : "checkmark.circle.fill")
                            .font(.system(size: 46)).foregroundStyle(video == nil ? Color.secondary : Theme.good)
                        Text(video?.lastPathComponent ?? "Videoyu buraya bırakın").font(.title3.weight(.semibold))
                        Text(video == nil ? "MOV veya MP4 · başınızın çevresinde 20–80 sn" : video!.deletingLastPathComponent().path)
                            .font(.callout).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
                        Button(video == nil ? "Video seç…" : "Başka video seç…") { choosing = true }
                    }
                    .padding(30)
                }
                .frame(height: 300)
                .onDrop(of: [.fileURL], isTargeted: $dropping) { providers in
                    _ = providers.first?.loadObject(ofClass: URL.self) { url, _ in
                        if let url { DispatchQueue.main.async { pick(url) } }
                    }
                    return true
                }
                TextField("Avatarın adı", text: $name).textFieldStyle(.roundedBorder).frame(maxWidth: 420)
                Button {
                    guard let video else { return }
                    let job = MakeAvatarJob(video: video, folder: library.newFolder(for: video), name: name.isEmpty ? video.deletingPathExtension().lastPathComponent : name)
                    maker.job = job
                    job.start()
                } label: {
                    Label("Avatarı oluştur", systemImage: "sparkles").frame(minWidth: 200)
                }
                .buttonStyle(.borderedProminent).controlSize(.large)
                .disabled(video == nil)
                if let problem = Paths.problem { Text(problem).font(.callout).foregroundStyle(.red) }
            }
            .frame(maxWidth: 560)
            Card(title: "İyi bir çekim için", symbol: "lightbulb") {
                VStack(alignment: .leading, spacing: 8) {
                    tip("arrow.triangle.2.circlepath", "Kamerayı başın çevresinde yavaşça gezdirin ya da başınızı yavaşça çevirin: ön, iki yan, alttan.")
                    tip("arrow.down.to.line", "Tepeyi ayrı bir bölümde gösterin: başınızı öne eğip birkaç saniye tutun. Kısa saçta o bölümden yalnız tepe alınır; perçem başınız dikken çekilenlerden gelir.")
                    tip("light.max", "Yumuşak, her yönden gelen ışık. Tek yandan sıcak lamba dokuda renk farkı bırakır.")
                    tip("person.crop.circle", "Yüzünüz gevşek, ağız kapalı. Saçın arkası için başka biri çekebilir.")
                    tip("mouth", "En sonda 2–3 saniye kameraya bakın ve dişleriniz birbirine değerken geniş gülümseyin: dişlerinizin ne kadar göründüğü buradan ölçülür; bu saniyeler 3B modele girmez.")
                    tip("timer", "Mac'te yaklaşık 4–7 dakika sürer; her aracın süresi ekranda görünür ve avatarla saklanır. Bu sırada uygulamayı kullanmaya devam edebilirsiniz.")
                }
            }
            .frame(width: 300)
        }
        .padding(36)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        .fileImporter(isPresented: $choosing, allowedContentTypes: [.movie, .quickTimeMovie, .mpeg4Movie]) { result in
            if case .success(let url) = result { pick(url) }
        }
    }

    private func pick(_ url: URL) {
        video = url
        if name.isEmpty { name = url.deletingPathExtension().lastPathComponent }
    }

    private func tip(_ symbol: String, _ text: String) -> some View {
        HStack(alignment: .top, spacing: 10) {
            Image(systemName: symbol).foregroundStyle(Theme.accent).frame(width: 20)
            Text(text).font(.callout).fixedSize(horizontal: false, vertical: true)
        }
    }
}

struct JobView: View {
    @ObservedObject var job: MakeAvatarJob
    @ObservedObject var library: AvatarLibrary
    @ObservedObject var maker: Maker

    var body: some View {
        HStack(alignment: .top, spacing: 24) {
            VStack(alignment: .leading, spacing: 16) {
                Text(job.name).font(.title2.weight(.semibold))
                Text(job.video.lastPathComponent).foregroundStyle(.secondary)
                // Ticks once a second while the tools run: the running step's and tool's times count up.
                TimelineView(.periodic(from: .now, by: 1)) { context in
                    let elapsed = job.elapsed(at: context.date)
                    VStack(alignment: .leading, spacing: 12) {
                        ScrollView {
                            VStack(alignment: .leading, spacing: 6) {
                                ForEach(job.steps) { step in
                                    StepRow(step: step, working: job.tools.contains { $0.time.step == step.id && $0.time.seconds == nil }, running: job.running, now: context.date)
                                    ForEach(job.tools.filter { $0.time.step == step.id }) { tool in
                                        ToolTimeRow(tool: tool.time, seconds: tool.time.seconds ?? tool.began.distance(to: context.date))
                                            .padding(.leading, 26)
                                    }
                                }
                            }
                            .padding(16)
                        }
                        .background(RoundedRectangle(cornerRadius: 12).fill(.background.secondary))
                        HStack {
                            Text(job.running ? "Geçen süre" : "Toplam süre").foregroundStyle(.secondary)
                            Text(Format.duration(elapsed)).font(.title3.weight(.semibold).monospacedDigit())
                            Spacer()
                            if !job.running && !job.tools.isEmpty { CopyTimes(name: job.name, timings: job.timings) }
                        }
                    }
                }
                if let failure = job.failure {
                    Label(failure, systemImage: "exclamationmark.triangle.fill").foregroundStyle(.red)
                }
                HStack {
                    if job.running {
                        Button(role: .destructive) { job.cancel() } label: { Label("Durdur", systemImage: "stop.fill") }
                    } else if let folder = job.finished {
                        Button {
                            library.reload()
                            library.selection = folder.lastPathComponent
                            maker.job = nil
                            maker.showing = false
                        } label: { Label("Avatarı aç", systemImage: "person.crop.square") }
                        .buttonStyle(.borderedProminent).controlSize(.large)
                    } else {
                        Button("Yeni video") { maker.job = nil }
                    }
                }
            }
            .frame(width: 520)
            VStack(alignment: .leading, spacing: 8) {
                Label("Araçların çıktısı", systemImage: "terminal").font(.headline)
                ScrollViewReader { reader in
                    ScrollView {
                        LazyVStack(alignment: .leading, spacing: 2) {
                            ForEach(Array(job.log.enumerated()), id: \.offset) { k, line in
                                Text(line).font(.caption.monospaced()).foregroundStyle(.secondary).textSelection(.enabled).id(k)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(10)
                    }
                    .background(RoundedRectangle(cornerRadius: 10).fill(Theme.canvas))
                    .onChange(of: job.log.count) { reader.scrollTo(job.log.count - 1, anchor: .bottom) }
                }
            }
        }
        .padding(30)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
    }
}

struct StepRow: View {
    let step: MakeAvatarJob.Step
    let working: Bool                // one of its tools runs now
    let running: Bool
    let now: Date

    var body: some View {
        HStack(spacing: 12) {
            Group {
                if step.ended != nil {
                    Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.good)
                } else if working && running {
                    ProgressView().controlSize(.small)
                } else {
                    Image(systemName: "circle").foregroundStyle(.tertiary)
                }
            }
            .frame(width: 20)
            Text(step.label).fontWeight(.semibold).foregroundStyle(step.began == nil ? .secondary : .primary)
            Spacer()
            if let began = step.began, step.ended != nil || running {
                Text(Format.duration(began.distance(to: step.ended ?? now))).font(.callout.weight(.semibold).monospacedDigit())
            }
        }
    }
}
