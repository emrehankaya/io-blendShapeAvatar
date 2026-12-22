import PhotosUI
import SwiftUI

/// A video picked from the photo library, copied to where the app can keep it.
private struct PickedVideo: Transferable {
    let url: URL

    static var transferRepresentation: some TransferRepresentation {
        FileRepresentation(importedContentType: .movie) { received in
            let folder = FileManager.default.temporaryDirectory.appendingPathComponent("picked_" + UUID().uuidString)
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let copy = folder.appendingPathComponent(received.file.lastPathComponent)
            try FileManager.default.copyItem(at: received.file, to: copy)
            return PickedVideo(url: copy)
        }
    }
}

/// Where a new avatar begins (the Mac app's "Videodan yeni avatar"): what will be filmed, how to film it well, and the two
/// ways to a video: filming it now, with guidance, or taking one from the photo library.
struct NewAvatarScreen: View {
    let onFilm: () -> Void
    let onVideo: (URL) -> Void              // the session made of a picked video

    @State private var picked: PhotosPickerItem?
    @State private var bringing = false
    @State private var problem: String?

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                Text("40 saniyelik bir video yeter. Avatarınız bu telefonda hazırlanır; videonuz telefondan çıkmaz.")
                    .font(.body).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)

                VStack(alignment: .leading, spacing: 0) {
                    part(1, "face.smiling", "Önden", "Kameraya düz bakın, yüzünüz gevşek, ağzınız kapalı")
                    part(2, "arrow.left.and.right", "İki yan", "Başınızı yavaşça bir yana, sonra öbür yana çevirin; kulaklarınız görünsün")
                    part(3, "arrow.down", "Alttan", "Başınız dik dururken telefonu aşağı indirin")
                    part(4, "comb", "Tepeden", "Telefon göz hizasındayken başınızı yavaşça öne eğin; saçınızın tepesi görünsün")
                    part(5, "mouth", "Dişler", "Göz hizasında, dişleriniz birbirine değerken geniş gülümseyin", last: true)
                }
                .padding(16)
                .background(Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))

                VStack(alignment: .leading, spacing: 12) {
                    Text("İyi bir çekim için").font(.headline)
                    tip("light.max", "Işık yumuşak olsun ve her yönden gelsin. Tek yandan gelen lamba yüzün yarısını koyu bırakır.")
                    tip("tortoise", "Yavaş dönün: hızlı dönünce görüntü bulanır.")
                    tip("eyeglasses", "Saçınız yüzünüzü ve kulaklarınızı kapatmasın, gözlüğünüzü çıkarın.")
                }
            }
            .padding(.horizontal, Theme.gutter)
            .padding(.vertical, 12)
        }
        .safeAreaInset(edge: .bottom) {
            VStack(spacing: 10) {
                Button(action: onFilm) { Label("Videoyu çek", systemImage: "video") }.buttonStyle(PrimaryButtonStyle())
                PhotosPicker(selection: $picked, matching: .videos, preferredItemEncoding: .current) { Label("Galeriden video seç", systemImage: "photo.on.rectangle") }
                    .buttonStyle(SecondaryButtonStyle())
            }
            .disabled(bringing)
            .padding(.horizontal, Theme.gutter).padding(.top, 12).padding(.bottom, 8)
            .background(.bar)
        }
        .navigationTitle("Videodan yeni avatar")
        .navigationBarTitleDisplayMode(.inline)
        .overlay {
            if bringing {
                VStack(spacing: 12) {
                    ProgressView()
                    Text("Video alınıyor…").font(.subheadline)
                }
                .padding(24)
                .background(.regularMaterial, in: RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
            }
        }
        .alert("Video alınamadı", isPresented: Binding(get: { problem != nil }, set: { if !$0 { problem = nil } })) { Button("Tamam") {} } message: { Text(problem ?? "") }
        .onChange(of: picked) { _, item in if let item { bring(item) } }
    }

    private func bring(_ item: PhotosPickerItem) {
        bringing = true
        Task {
            defer { bringing = false; picked = nil }
            do {
                guard let video = try await item.loadTransferable(type: PickedVideo.self) else { throw AvatarPipeline.Failure.message("Seçilen dosya bir video değil.") }
                let documents = AvatarLibrary.documents
                let session = try await Task.detached(priority: .userInitiated) {
                    defer { try? FileManager.default.removeItem(at: video.url.deletingLastPathComponent()) }
                    return try FilmInfo.bring(video.url, to: documents)
                }.value
                onVideo(session)
            } catch { problem = error.localizedDescription }
        }
    }

    private func part(_ number: Int, _ symbol: String, _ title: String, _ words: String, last: Bool = false) -> some View {
        HStack(alignment: .top, spacing: 14) {
            VStack(spacing: 0) {
                Image(systemName: symbol)
                    .font(.system(size: 17, weight: .semibold)).foregroundStyle(Theme.accent)
                    .frame(width: 40, height: 40)
                    .background(Theme.accent.opacity(0.13), in: Circle())
                if !last { Rectangle().fill(Color.primary.opacity(0.12)).frame(width: 1.5).frame(maxHeight: .infinity) }
            }
            VStack(alignment: .leading, spacing: 3) {
                Text("\(number). \(title)").font(.body.weight(.semibold))
                Text(words).font(.subheadline).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            .padding(.top, 2).padding(.bottom, last ? 0 : 18)
        }
        .fixedSize(horizontal: false, vertical: true)
        .accessibilityElement(children: .combine)
    }

    private func tip(_ symbol: String, _ words: String) -> some View {
        HStack(alignment: .top, spacing: 12) {
            Image(systemName: symbol).foregroundStyle(Theme.warn).frame(width: 24)
            Text(words).font(.subheadline).fixedSize(horizontal: false, vertical: true)
        }
    }
}
