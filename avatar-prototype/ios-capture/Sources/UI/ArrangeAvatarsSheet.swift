import SwiftUI

/// The avatars as a list: dragged by the handle to another place, renamed by touching the name. Both are kept at once.
struct ArrangeAvatarsSheet: View {
    @ObservedObject var library: AvatarLibrary
    @Environment(\.dismiss) private var dismiss
    @State private var names: [String: String] = [:]         // what is written in the fields, by the avatar's id
    @FocusState private var writing: String?
    @State private var problem: String?

    var body: some View {
        NavigationStack {
            List {
                Section {
                    ForEach(library.avatars) { entry in
                        HStack(spacing: 12) {
                            PhotoThumbnail(url: entry.picture)
                                .frame(width: 44, height: 55)
                                .clipShape(RoundedRectangle(cornerRadius: 9, style: .continuous))
                            VStack(alignment: .leading, spacing: 2) {
                                TextField(entry.title, text: Binding(get: { names[entry.id] ?? entry.name ?? "" }, set: { names[entry.id] = $0 }))
                                    .font(.body.weight(.medium))
                                    .focused($writing, equals: entry.id)
                                    .submitLabel(.done)
                                    .textInputAutocapitalization(.words)
                                    .autocorrectionDisabled()
                                Text(entry.summary).font(.footnote).foregroundStyle(.secondary).lineLimit(1)
                            }
                            if entry.id != writing {
                                Image(systemName: "pencil").font(.footnote).foregroundStyle(.tertiary).accessibilityHidden(true)
                            } else {
                                Button { names[entry.id] = "" } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.tertiary).frame(width: 32, height: 44) }
                                    .buttonStyle(.plain)
                                    .accessibilityLabel("Adı temizle")
                            }
                        }
                        .contentShape(Rectangle())
                        .onTapGesture { writing = entry.id }
                    }
                    .onMove { library.move(from: $0, to: $1) }
                } footer: {
                    Text("Sırayı değiştirmek için sağdaki tutamacı sürükleyin, adı değiştirmek için üstüne dokunun.")
                }
            }
            .environment(\.editMode, .constant(.active))              // the handles are always there
            .scrollDismissesKeyboard(.interactively)
            .navigationTitle("Avatarlarım")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Bitti") { if keep(all: true) { dismiss() } } } }
            .alert("Ad değiştirilemedi", isPresented: Binding(get: { problem != nil }, set: { if !$0 { problem = nil } })) {
                Button("Tamam") {}
            } message: { Text(problem ?? "") }
        }
        .onChange(of: writing) { _, _ in _ = keep(all: false) }         // another name was touched, or the keyboard closed
        .onDisappear { _ = keep(all: true) }                          // the sheet was drawn down
    }

    /// Writes the names that were changed; not the one still being written, unless all. False when one could not be written.
    private func keep(all: Bool) -> Bool {
        for (id, name) in names where all || id != writing {
            guard let entry = library.avatars.first(where: { $0.id == id }) else { continue }
            if name != entry.name ?? "", let why = library.rename(entry, to: name) {
                problem = why
                return false
            }
            names[id] = nil
        }
        return true
    }
}
