import SwiftUI

/// Where the app can go from the home screen.
enum Route: Hashable {
    case capture
    case processing(session: URL)
    case speak(avatar: URL)
}

/// The app: home screen at the root; capture, processing and the speaking avatar pushed on top.
struct ContentView: View {
    @StateObject private var library = AvatarLibrary()
    // "-open capture" on the command line starts on the camera (for checking it from a computer).
    @State private var path: [Route] = {
        let arguments = CommandLine.arguments
        if let i = arguments.firstIndex(of: "-open"), i + 1 < arguments.count, arguments[i + 1] == "capture" { return [.capture] }
        return []
    }()

    var body: some View {
        NavigationStack(path: $path) {
            HomeScreen(library: library, path: $path)
                .navigationDestination(for: Route.self) { route in
                    switch route {
                    case .capture:
                        CaptureScreen { session in
                            // The finished capture takes the camera's place, so "back" from processing goes home.
                            path = [.processing(session: session)]
                        } onCancel: {
                            path.removeAll()
                        }
                    case .processing(let session):
                        ProcessingScreen(session: session) { avatar in
                            library.reload()
                            library.selectedID = session.lastPathComponent
                            path = [.speak(avatar: avatar)]
                        } onRetake: {
                            path = [.capture]
                        } onClose: {
                            path.removeAll()
                        }
                    case .speak(let avatar):
                        SpeakingScreen(avatarFolder: avatar) {
                            path.removeAll()
                        } onRetake: {
                            path = [.capture]
                        }
                    }
                }
        }
        .onAppear {
            library.reload()
            // "-open speak" on the command line starts on the avatar screen (add "-live" for its mirror mode).
            if let i = CommandLine.arguments.firstIndex(of: "-open"), i + 1 < CommandLine.arguments.count,
               CommandLine.arguments[i + 1] == "speak", path.isEmpty, let avatar = library.current?.avatarFolder {
                path = [.speak(avatar: avatar)]
            }
            // "-open remake": makes the shown avatar again from its own photos, as the home screen's menu does.
            if let i = CommandLine.arguments.firstIndex(of: "-open"), i + 1 < CommandLine.arguments.count,
               CommandLine.arguments[i + 1] == "remake", path.isEmpty, let current = library.current {
                path = [.processing(session: current.folder)]
            }
        }
    }
}
