import SwiftUI

/// The first screen: the current avatar, alive, with the two things one does with it (make it speak,
/// take a new capture), and the earlier captures underneath.
struct HomeScreen: View {
    @ObservedObject var library: AvatarLibrary
    @Binding var path: [Route]
    @State private var showTools = false
    @State private var deleting: CaptureEntry?
    @State private var remaking: CaptureEntry?
    @State private var renaming: CaptureEntry?
    @State private var newName = ""
    @State private var problem: String?
    @State private var detailed: CaptureEntry?
    @State private var arranging = CommandLine.arguments.contains("-arrange")      // (on the command line: for checking from a computer)
    @State private var inputs = FaceInputs()            // the avatar waits, looking about (the shared controller's idle life)

    var body: some View {
        Group {
            if let current = library.current, let avatar = current.avatarFolder {
                content(current: current, avatar: avatar)
            } else {
                emptyState
            }
        }
        .navigationTitle("Avatarım")
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                Button { showTools = true } label: { Image(systemName: "wrench.and.screwdriver") }
                    .accessibilityLabel("Geliştirici araçları")
            }
        }
        .sheet(isPresented: $showTools) { DeveloperScreen(library: library) }
        .onAppear { library.reload() }
        .task { await library.prepareThumbnails() }
        .confirmationDialog("Bu avatar silinsin mi?", isPresented: Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } }),
                            titleVisibility: .visible, presenting: deleting) { entry in
            Button(entry.fromMac || entry.ready ? "Avatarı sil" : entry.film != nil ? "Avatarı ve videosunu sil" : "Avatarı ve fotoğraflarını sil", role: .destructive) {
                withAnimation(.easeInOut(duration: 0.25)) { library.delete(entry) }
            }
            Button("Vazgeç", role: .cancel) {}
        } message: { entry in
            Text(entry.ready ? "\(entry.title) avatarı bu telefondan silinir. Geri gelmesi için uygulamanın yeniden yüklenmesi gerekir."
                 : entry.fromMac ? "\(entry.title) avatarı bu telefondan silinir; Mac'teki kalır."
                               : "\(Format.day(entry.date)) tarihli çekimin \(entry.film != nil ? "videosu" : "fotoğrafları") ve avatarı bu telefondan silinir. Geri alınamaz.")
        }
        .alert("Avatarın adını değiştir", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } }), presenting: renaming) { entry in
            TextField("Ad", text: $newName)
            Button("Kaydet") { problem = library.rename(entry, to: newName) }
            Button("Vazgeç", role: .cancel) {}
        } message: { entry in Text("Şimdiki adı: \(entry.title)") }
        .alert("Ad değiştirilemedi", isPresented: Binding(get: { problem != nil }, set: { if !$0 { problem = nil } })) {
            Button("Tamam") {}
        } message: { Text(problem ?? "") }
        .sheet(item: $detailed) { AvatarDetailsSheet(entry: $0) }
        .sheet(isPresented: $arranging) { ArrangeAvatarsSheet(library: library) }
        // The video (or the photos) of every capture stays on the phone, so its avatar can be made again from them: with the
        // method as it is today, which may have changed since the avatar was made.
        .confirmationDialog("Avatar yeniden oluşturulsun mu?", isPresented: Binding(get: { remaking != nil }, set: { if !$0 { remaking = nil } }),
                            titleVisibility: .visible, presenting: remaking) { entry in
            Button("Yeniden oluştur") { path.append(.processing(session: entry.folder)) }
            Button("Vazgeç", role: .cancel) {}
        } message: { entry in
            Text("\(Format.day(entry.date)) tarihli çekimin \(entry.film != nil ? "videosundan" : "\(entry.photos.count) fotoğrafından") avatar yeniden oluşturulur ve şimdikinin yerini alır. Yeni çekim gerekmez.")
        }
    }

    private func content(current: CaptureEntry, avatar: URL) -> some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                Button { path.append(.speak(avatar: avatar)) } label: {
                    // Drawn only while the home screen is in front and nothing else draws an avatar: one Filament engine at a time.
                    ZStack(alignment: .topLeading) {
                        if path.isEmpty && !library.preparing {
                            AvatarLiveView(avatarFolder: avatar, scene: "ev", inputs: inputs)
                            OverlayChip(text: "Canlı", systemImage: "dot.radiowaves.left.and.right").padding(12)
                        } else {
                            Color.black
                            if library.preparing { ProgressView().tint(.white).frame(maxWidth: .infinity, maxHeight: .infinity) }
                        }
                    }
                    .aspectRatio(1, contentMode: .fit)          // square, so the row of avatars below stays on the first screen
                    .clipShape(RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Avatarı aç")

                HStack {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(current.title).font(.headline).lineLimit(1)
                        Text(current.summary).font(.subheadline).foregroundStyle(.secondary)
                    }
                    Spacer()
                    Menu { choices(for: current) } label: {
                        Image(systemName: "ellipsis")
                            .font(.body.weight(.semibold))
                            .foregroundStyle(.secondary)
                            .frame(width: 40, height: 40)
                            .background(Color.primary.opacity(0.06), in: Circle())
                    }
                    .accessibilityLabel("Avatar seçenekleri")
                }

                HStack(spacing: 12) {
                    Button { path.append(.speak(avatar: avatar)) } label: { Label("Konuştur", systemImage: "play.fill") }
                        .buttonStyle(PrimaryButtonStyle())
                    Button { path.append(.new) } label: { Label("Yeni avatar", systemImage: "video.badge.plus") }
                        .buttonStyle(SecondaryButtonStyle())
                }

                if library.avatars.count > 1 {
                    HStack {
                        Text("Avatarlarım").foregroundStyle(.secondary)
                        Spacer()
                        Button("Düzenle") { arranging = true }
                            .foregroundStyle(Theme.accent)
                            .frame(minHeight: 44)
                            .contentShape(Rectangle())
                            .accessibilityLabel("Avatarların sırasını ve adlarını düzenle")
                    }
                    .font(.subheadline.weight(.medium))
                    .padding(.bottom, -8)
                    // Every avatar made on this phone; a touch brings it to the top. Hold for more.
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(alignment: .top, spacing: 12) {
                            ForEach(library.avatars) { entry in
                                AvatarTile(entry: entry, selected: entry.id == current.id) {
                                    withAnimation(.easeInOut(duration: 0.25)) { library.selectedID = entry.id }
                                }
                                .contextMenu { choices(for: entry) }
                            }
                        }
                        .padding(.horizontal, Theme.gutter)
                        .padding(.vertical, 4)
                    }
                    .padding(.horizontal, -Theme.gutter)
                }

                let unfinished = library.unfinished
                if !unfinished.isEmpty {
                    Text("Avatarı oluşturulmamış çekimler")
                        .font(.subheadline.weight(.medium))
                        .foregroundStyle(.secondary)
                        .padding(.top, 8)
                    VStack(spacing: 0) {
                        ForEach(unfinished) { entry in
                            CaptureRow(entry: entry) {
                                path.append(.processing(session: entry.folder))
                            } onDelete: {
                                deleting = entry
                            }
                            if entry.id != unfinished.last?.id { Divider().padding(.leading, 64) }
                        }
                    }
                    .background(Color.primary.opacity(0.04), in: RoundedRectangle(cornerRadius: Theme.smallCorner, style: .continuous))
                }
            }
            .padding(.horizontal, Theme.gutter)
            .padding(.bottom, 24)
        }
    }

    /// What can be done with an avatar: the Mac app's side bar menu, and making it again.
    @ViewBuilder private func choices(for entry: CaptureEntry) -> some View {
        Button { detailed = entry } label: { Label("Ayrıntılar…", systemImage: "info.circle") }
        Button {
            newName = entry.name ?? ""
            renaming = entry
        } label: { Label("Adını değiştir…", systemImage: "pencil") }
        if !entry.photos.isEmpty || entry.film != nil {
            Button { remaking = entry } label: { Label(entry.film != nil ? "Aynı videodan yeniden oluştur" : "Aynı fotoğraflarla yeniden oluştur", systemImage: "arrow.triangle.2.circlepath") }
        }
        Button(role: .destructive) { deleting = entry } label: { Label("Sil", systemImage: "trash") }
    }

    private var emptyState: some View {
        VStack(spacing: 20) {
            Spacer()
            Image(systemName: "face.smiling")
                .font(.system(size: 64, weight: .light))
                .foregroundStyle(.secondary)
            VStack(spacing: 8) {
                Text("İlk avatarınızı oluşturun").font(.title2.weight(.semibold))
                Text("Yarım dakikalık bir video çekin ya da galeriden seçin. Avatarınız bu telefonda hazırlanır.")
                    .font(.body)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
            }
            let waiting = library.unfinished.first
            Button { path.append(.new) } label: { Label("Başla", systemImage: "video.badge.plus") }
                .buttonStyle(PrimaryButtonStyle())
            if let waiting {
                // Photos are on the phone but their avatar was never made (or failed).
                Button { path.append(.processing(session: waiting.folder)) } label: { Text("Son çekimden oluştur (\(Format.day(waiting.date)))") }
                    .buttonStyle(SecondaryButtonStyle())
            }
            Spacer()
            Spacer()
        }
        .padding(.horizontal, 32)
    }
}

/// One avatar in the row of avatars: its picture, ringed when it is the one shown above.
private struct AvatarTile: View {
    let entry: CaptureEntry
    let selected: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 6) {
                PhotoThumbnail(url: entry.picture)
                    .frame(width: 76, height: 95)
                    .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                    .overlay {
                        RoundedRectangle(cornerRadius: 14, style: .continuous)
                            .strokeBorder(selected ? Color.primary : Color.primary.opacity(0.1), lineWidth: selected ? 3 : 1)
                    }
                Text(entry.title)
                    .font(.caption2)
                    .foregroundStyle(selected ? .primary : .secondary)
                    .lineLimit(1)
            }
            .frame(width: 84)
        }
        .buttonStyle(.plain)
        .accessibilityLabel("\(entry.title) avatarı" + (selected ? ", gösteriliyor" : ""))
    }
}

/// A capture without an avatar, in the list on the home screen.
private struct CaptureRow: View {
    let entry: CaptureEntry
    let action: () -> Void
    let onDelete: () -> Void

    var body: some View {
        HStack(spacing: 4) {
            row
            Menu {
                Button(action: action) { Label("Avatarı oluştur", systemImage: "sparkles") }
                Button(role: .destructive, action: onDelete) { Label("Çekimi sil", systemImage: "trash") }
            } label: {
                Image(systemName: "ellipsis")
                    .font(.footnote.weight(.semibold))
                    .foregroundStyle(.secondary)
                    .frame(width: 40, height: 44)
            }
            .accessibilityLabel("Çekim seçenekleri")
        }
    }

    private var row: some View {
        Button(action: action) {
            HStack(spacing: 12) {
                PhotoThumbnail(url: entry.picture)
                    .frame(width: 40, height: 52)
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                VStack(alignment: .leading, spacing: 2) {
                    Text(Format.day(entry.date)).font(.body)
                    Text("Avatarı oluşturmak için dokunun")
                        .lineLimit(1)
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                Spacer()
                Image(systemName: "sparkles")
                    .font(.footnote.weight(.semibold))
                    .foregroundStyle(.tertiary)
            }
            .padding(.leading, 12).padding(.vertical, 8)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

/// Tools that are for development, kept away from the main screens.
struct DeveloperScreen: View {
    @ObservedObject var library: AvatarLibrary
    @Environment(\.dismiss) private var dismiss
    @State private var showSpeedTest = false

    var body: some View {
        NavigationStack {
            List {
                if Bundle.main.path(forResource: "bench_fixture", ofType: "pack") != nil {      // (development builds only)
                    Section {
                        Button { showSpeedTest = true } label: { Label("Hız testi", systemImage: "speedometer") }
                    } footer: {
                        Text("Oturtma çekirdeğini kayıtlı bir çekimde çalıştırır ve bu telefondaki süreleri gösterir.")
                    }
                }
                if let current = library.current {
                    Section {
                        ShareLink(items: files(of: current)) { Label("Çekim dosyalarını paylaş", systemImage: "square.and.arrow.up") }
                        LabeledContent("Klasör", value: current.folder.lastPathComponent)
                        LabeledContent("İçerik", value: current.summary)
                    } header: {
                        Text("Gösterilen çekim")
                    } footer: {
                        Text("Çekimin videosu, ondan seçilen kareler ve üretilen avatar dosyaları. Dosyalar uygulamasında da \"3dAvatar\" altında görünür.")
                    }
                }
                Section {
                    LabeledContent("Avatar sayısı", value: "\(library.avatars.count)")
                    LabeledContent("Çekim sayısı", value: "\(library.entries.count)")
                    LabeledContent("Sürüm", value: Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "-")
                } header: {
                    Text("Uygulama")
                }
            }
            .navigationTitle("Geliştirici araçları")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Bitti") { dismiss() } } }
            .sheet(isPresented: $showSpeedTest) { SpeedTestView() }
        }
    }

    private func files(of entry: CaptureEntry) -> [URL] {
        ((try? FileManager.default.contentsOfDirectory(at: entry.folder, includingPropertiesForKeys: nil)) ?? [] + (entry.film.map { [$0.url(entry.folder)] } ?? []))
            .filter { !$0.hasDirectoryPath }
            .sorted { $0.lastPathComponent < $1.lastPathComponent }
    }
}
