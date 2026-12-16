import SwiftUI

/// What there is to know about an avatar: from which video, when, how large, and how long each of the tools that made it
/// took. Opened from the avatar's menu in the side bar.
struct AvatarDetailsView: View {
    let item: AvatarItem
    let close: () -> Void
    @State private var size: Int64?

    private var timings: MakingTimings? { MakingTimings.load(item.folder) }

    var body: some View {
        let timings = timings
        VStack(spacing: 0) {
            HStack(spacing: 14) {
                AsyncImage(url: item.thumbnail) { $0.resizable().aspectRatio(contentMode: .fill) } placeholder: { Color.gray.opacity(0.2) }
                    .frame(width: 64, height: 64).clipShape(RoundedRectangle(cornerRadius: 12))
                VStack(alignment: .leading, spacing: 3) {
                    Text(item.name).font(.title2.weight(.semibold)).lineLimit(1)
                    if let created = item.created { Text(Format.day.string(from: created)).foregroundStyle(.secondary) }
                }
                Spacer()
            }
            .padding(20)
            Divider()
            ScrollView {
                VStack(alignment: .leading, spacing: 18) {
                    Grid(alignment: .leadingFirstTextBaseline, horizontalSpacing: 14, verticalSpacing: 7) {
                        row("Video", item.video.map { URL(fileURLWithPath: $0).lastPathComponent } ?? "bilinmiyor", help: item.video)
                        row("Klasör", item.folder.lastPathComponent, help: item.folder.path)
                        row("Diskte", size.map { ByteCountFormatter.string(fromByteCount: $0, countStyle: .file) } ?? "ölçülüyor…", help: "Avatarın dosyaları ve üretimden kalan kareler ile 3B modeller")
                    }
                    VStack(alignment: .leading, spacing: 10) {
                        HStack {
                            Label("Üretim süreleri", systemImage: "stopwatch").font(.headline)
                            Spacer()
                            if let timings { Text("Toplam " + Format.duration(timings.seconds)).font(.headline.monospacedDigit()) }
                        }
                        if let timings {
                            MakingTimesTable(timings: timings)
                                .padding(14).background(RoundedRectangle(cornerRadius: 12).fill(.background.secondary))
                            if timings.tasks.contains(where: { $0.began != nil }) {
                                Text("Birbirini beklemeyen işlemler aynı anda çalışır; bu yüzden sürelerin toplamı, toplam süreden uzundur.")
                                    .font(.caption).foregroundStyle(.secondary)
                            }
                        } else {
                            Text("Bu avatarın süreleri yok: süreler kaydedilmeye başlamadan önce yapılmış.").foregroundStyle(.secondary)
                        }
                    }
                }
                .padding(20)
            }
            Divider()
            HStack {
                Button { NSWorkspace.shared.activateFileViewerSelecting([item.folder]) } label: { Label("Finder'da Göster", systemImage: "folder") }
                if let timings { CopyTimes(name: item.name, timings: timings) }
                Spacer()
                Button("Kapat", action: close).keyboardShortcut(.cancelAction)
            }
            .controlSize(.regular)
            .padding(16)
        }
        .frame(width: 560, height: timings == nil ? 380 : 700)
        .task(id: item.id) { size = await Self.size(of: item.folder) }
    }

    private func row(_ what: String, _ value: String, help: String?) -> some View {
        GridRow {
            Text(what).foregroundStyle(.secondary)
            Text(value).lineLimit(1).truncationMode(.middle).textSelection(.enabled).help(help ?? value)
        }
    }

    private static func size(of folder: URL) async -> Int64 {
        await Task.detached(priority: .utility) {
            let keys: Set<URLResourceKey> = [.totalFileAllocatedSizeKey]
            let files = FileManager.default.enumerator(at: folder, includingPropertiesForKeys: Array(keys))
            var sum: Int64 = 0
            while let file = files?.nextObject() as? URL { sum += Int64((try? file.resourceValues(forKeys: keys))?.totalFileAllocatedSize ?? 0) }
            return sum
        }.value
    }
}
