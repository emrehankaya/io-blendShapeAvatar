import SwiftUI

/// What there is to know about an avatar: from what it was made, when, how large it is, and how long making it took (the
/// Mac app's details window).
struct AvatarDetailsSheet: View {
    let entry: CaptureEntry
    @Environment(\.dismiss) private var dismiss
    @State private var size: Int64?

    var body: some View {
        let timings = MakingTimings.load(entry.folder)
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    HStack(spacing: 14) {
                        PhotoThumbnail(url: entry.picture)
                            .frame(width: 72, height: 90)
                            .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                        VStack(alignment: .leading, spacing: 3) {
                            Text(entry.title).font(.title2.weight(.semibold)).lineLimit(2)
                            Text(entry.summary).font(.subheadline).foregroundStyle(.secondary)
                        }
                    }
                    VStack(spacing: 0) {
                        row("Kaynak", entry.ready ? "Uygulamayla geldi" : entry.fromMac ? "Mac'te videodan" : entry.film.map { $0.source == "camera" ? "Bu telefonda çekilen video" : $0.original ?? "Galerideki video" } ?? "Bu telefonda çekilen fotoğraflar")
                        if let film = entry.film {
                            Divider()
                            row("Video", "\(Format.clock(film.seconds)) · \(film.width) × \(film.height)")
                        }
                        Divider()
                        row("Klasör", entry.folder.lastPathComponent)
                        Divider()
                        row("Diskte", size.map { ByteCountFormatter.string(fromByteCount: $0, countStyle: .file) } ?? "ölçülüyor…")
                    }
                    .padding(.horizontal, 14)
                    .background(Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
                    VStack(alignment: .leading, spacing: 10) {
                        HStack {
                            Label("Üretim süreleri", systemImage: "stopwatch").font(.headline)
                            Spacer()
                            if let timings { Text(Format.duration(timings.seconds)).font(.headline.monospacedDigit()) }
                        }
                        if let timings {
                            MakingTimesTable(timings: timings)
                                .padding(14)
                                .background(Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
                            CopyTimes(name: entry.title, timings: timings).cardButtons()
                        } else {
                            Text(entry.ready ? "Bu avatar uygulamayla hazır geldi, üretim süreleri yok." : "Bu avatarın süreleri yok: süreler kaydedilmeye başlamadan önce yapılmış. Yeniden oluşturulursa kaydedilir.")
                                .font(.subheadline).foregroundStyle(.secondary)
                        }
                    }
                }
                .padding(Theme.gutter)
            }
            .navigationTitle("Ayrıntılar")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Bitti") { dismiss() } } }
        }
        .task { size = await Self.size(of: entry.folder) }
    }

    private func row(_ what: String, _ value: String) -> some View {
        HStack {
            Text(what).foregroundStyle(.secondary)
            Spacer(minLength: 12)
            Text(value).lineLimit(1).truncationMode(.middle)
        }
        .font(.subheadline)
        .padding(.vertical, 12)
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
