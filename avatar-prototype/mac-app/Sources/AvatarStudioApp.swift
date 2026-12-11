import SwiftUI

@main
struct AvatarStudioApp: App {
    @StateObject private var library = AvatarLibrary()
    @StateObject private var maker = Maker()

    var body: some Scene {
        WindowGroup("Avatar Stüdyo") {
            ContentView(library: library, maker: maker)
                .frame(minWidth: 1180, minHeight: 760)
                .tint(Theme.accent)
        }
        .windowToolbarStyle(.unified)
        .commands {
            CommandGroup(replacing: .newItem) {
                Button("Videodan Yeni Avatar…") { maker.showing = true }.keyboardShortcut("n")
            }
        }
    }
}

/// The "new avatar from a video" screen and the job it runs (one at a time).
final class Maker: ObservableObject {
    @Published var showing = false
    @Published var job: MakeAvatarJob?
}
