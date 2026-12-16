import SwiftUI

struct ContentView: View {
    @ObservedObject var library: AvatarLibrary
    @ObservedObject var maker: Maker

    var body: some View {
        NavigationSplitView {
            Sidebar(library: library, maker: maker)
                .navigationSplitViewColumnWidth(min: 230, ideal: 260, max: 320)
        } detail: {
            if maker.showing {
                MakeAvatarView(library: library, maker: maker)
            } else if let item = library.item(library.selection) {
                AvatarStudioView(item: item, library: library, maker: maker)
                    .id(item.id)
            } else {
                EmptyLibrary(maker: maker)
            }
        }
        .onAppear { library.reload() }
    }
}

struct Sidebar: View {
    @ObservedObject var library: AvatarLibrary
    @ObservedObject var maker: Maker
    @State private var renaming: AvatarItem?
    @State private var newName = ""
    @State private var problem: String?
    @State private var detailed: AvatarItem?

    private func rename(_ item: AvatarItem) {
        newName = item.name
        renaming = item
    }

    var body: some View {
        VStack(spacing: 0) {
            List(selection: Binding(get: { maker.showing ? nil : library.selection },
                                    set: { library.selection = $0; if $0 != nil { maker.showing = false } })) {
                if let job = maker.job {
                    Section("Hazırlanıyor") { JobRow(job: job).onTapGesture { maker.showing = true } }
                }
                Section("Avatarlar") {
                    ForEach(library.items) { item in
                        AvatarRow(item: item)
                            .tag(item.id)
                            .contextMenu {
                                Button("Ayrıntılar…") { detailed = item }
                                Button("Adını Değiştir…") { rename(item) }
                                Button("Finder'da Göster") { NSWorkspace.shared.activateFileViewerSelecting([item.folder]) }
                                Divider()
                                Button("Çöp Sepetine Taşı", role: .destructive) { library.moveToTrash(item) }
                            }
                    }
                }
            }
            .listStyle(.sidebar)
            Divider()
            Button {
                maker.showing = true
            } label: {
                Label("Videodan yeni avatar", systemImage: "video.badge.plus")
                    .frame(maxWidth: .infinity)
            }
            .buttonStyle(.borderedProminent)
            .controlSize(.large)
            .padding(12)
        }
        .sheet(item: $detailed) { item in AvatarDetailsView(item: item) { detailed = nil } }
        .alert("Avatarın adını değiştir", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } }), presenting: renaming) { item in
            TextField("Ad", text: $newName)
            Button("Kaydet") { problem = library.rename(item, to: newName) }.keyboardShortcut(.defaultAction)
            Button("Vazgeç", role: .cancel) {}
        } message: { item in Text("Şimdiki adı: \(item.name)") }
        .alert("Ad değiştirilemedi", isPresented: Binding(get: { problem != nil }, set: { if !$0 { problem = nil } })) {
            Button("Tamam") {}
        } message: { Text(problem ?? "") }
        .toolbar {
            ToolbarItem {
                Button { detailed = library.item(library.selection) } label: { Label("Ayrıntılar", systemImage: "info.circle") }
                    .help("Seçili avatarın ayrıntıları ve üretim süreleri")
                    .disabled(maker.showing || library.item(library.selection) == nil)
            }
            ToolbarItem {
                Button { if let item = library.item(library.selection) { rename(item) } } label: { Label("Adını değiştir", systemImage: "pencil") }
                    .help("Seçili avatarın adını değiştir")
                    .disabled(maker.showing || library.item(library.selection) == nil)
            }
            ToolbarItem { Button { library.reload() } label: { Label("Yenile", systemImage: "arrow.clockwise") } }
        }
    }
}

struct AvatarRow: View {
    let item: AvatarItem

    var body: some View {
        HStack(spacing: 10) {
            AsyncImage(url: item.thumbnail) { image in
                image.resizable().aspectRatio(contentMode: .fill)
            } placeholder: {
                Color.gray.opacity(0.2)
            }
            .frame(width: 42, height: 42)
            .clipShape(RoundedRectangle(cornerRadius: 8))
            VStack(alignment: .leading, spacing: 2) {
                Text(item.name).font(.body.weight(.medium)).lineLimit(1)
                Text(item.created.map { Format.day.string(from: $0) } ?? item.id).font(.caption).foregroundStyle(.secondary).lineLimit(1)
            }
        }
        .padding(.vertical, 3)
    }
}

struct JobRow: View {
    @ObservedObject var job: MakeAvatarJob

    var body: some View {
        HStack(spacing: 10) {
            if job.running { ProgressView().controlSize(.small) } else if job.finished != nil {
                Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.good)
            } else { Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(Theme.warn) }
            VStack(alignment: .leading, spacing: 2) {
                Text(job.name).lineLimit(1)
                Text(job.running ? "Adım \(job.current)/5" : (job.finished != nil ? "Hazır" : "Durdu")).font(.caption).foregroundStyle(.secondary)
            }
        }
    }
}

struct EmptyLibrary: View {
    @ObservedObject var maker: Maker

    var body: some View {
        VStack(spacing: 16) {
            Image(systemName: "person.crop.square.badge.camera").font(.system(size: 54)).foregroundStyle(.secondary)
            Text("Henüz avatar yok").font(.title2.weight(.semibold))
            Text("Başınızın çevresinde çekilmiş bir videodan avatar oluşturun.").foregroundStyle(.secondary)
            Button("Videodan yeni avatar") { maker.showing = true }.buttonStyle(.borderedProminent).controlSize(.large)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}
