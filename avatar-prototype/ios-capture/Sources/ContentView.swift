import Photos
import SwiftUI

/// Where the app can go from the home screen.
enum Route: Hashable {
    case new                            // a new avatar: film a video or pick one
    case capture                        // the camera
    case processing(session: URL)
    case speak(avatar: URL)
}

/// The app: home screen at the root; filming, processing and the speaking avatar pushed on top.
struct ContentView: View {
    @StateObject private var library = AvatarLibrary()
    // "-open capture" on the command line starts on the camera (for checking it from a computer; with -filmtest a stored
    // video takes the camera's place), "-open new" on the screen before it.
    @State private var path: [Route] = {
        let arguments = CommandLine.arguments
        if let i = arguments.firstIndex(of: "-open"), i + 1 < arguments.count, arguments[i + 1] == "capture" { return [.capture] }
        if let i = arguments.firstIndex(of: "-open"), i + 1 < arguments.count, arguments[i + 1] == "new" { return [.new] }
        return []
    }()

    var body: some View {
        NavigationStack(path: $path) {
            HomeScreen(library: library, path: $path)
                .navigationDestination(for: Route.self) { route in
                    switch route {
                    case .new:
                        NewAvatarScreen { path = [.new, .capture] } onVideo: { session in path = [.processing(session: session)] }
                    case .capture:
                        CaptureScreen { session in
                            // The finished capture takes the camera's place, so "back" from processing goes home.
                            path = [.processing(session: session)]
                        } onCancel: {
                            path = [.new]
                        }
                    case .processing(let session):
                        ProcessingScreen(session: session) { avatar in
                            library.reload()
                            library.selectedID = session.lastPathComponent
                            path = [.speak(avatar: avatar)]
                        } onRetake: {
                            path = [.new]
                        } onClose: {
                            path.removeAll()
                        }
                    case .speak(let avatar):
                        SpeakingScreen(avatarFolder: avatar) {
                            path.removeAll()
                        } onRetake: {
                            path = [.new]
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
            // "-open video <file in Documents>": makes an avatar from that video, as if it had been picked in the gallery.
            if let i = CommandLine.arguments.firstIndex(of: "-open"), i + 2 < CommandLine.arguments.count, CommandLine.arguments[i + 1] == "video", path.isEmpty {
                let file = AvatarLibrary.documents.appendingPathComponent(CommandLine.arguments[i + 2])
                Task {
                    do { path = [.processing(session: try await Task.detached { try FilmInfo.bring(file, to: file.deletingLastPathComponent()) }.value)] }
                    catch { print("BRING error: \(error.localizedDescription)") }
                }
            }
            // "-open gallery <file in Documents> ...": puts those videos into the phone's photo library (the phone asks the first time).
            if let i = CommandLine.arguments.firstIndex(of: "-open"), i + 2 < CommandLine.arguments.count, CommandLine.arguments[i + 1] == "gallery" {
                let files = CommandLine.arguments[(i + 2)...].map { AvatarLibrary.documents.appendingPathComponent($0) }
                PHPhotoLibrary.requestAuthorization(for: .addOnly) { status in
                    print("GALLERY allowed: \(status == .authorized || status == .limited)")
                    guard status == .authorized || status == .limited else { return }
                    for file in files {
                        do {
                            try PHPhotoLibrary.shared().performChangesAndWait { PHAssetChangeRequest.creationRequestForAssetFromVideo(atFileURL: file) }
                            print("GALLERY \(file.lastPathComponent): in the photo library")
                        } catch { print("GALLERY \(file.lastPathComponent): \(error.localizedDescription)") }
                    }
                    print("GALLERY done")
                }
            }
            // "-open remake": makes the shown avatar again from its own photos, as the home screen's menu does.
            if let i = CommandLine.arguments.firstIndex(of: "-open"), i + 1 < CommandLine.arguments.count,
               CommandLine.arguments[i + 1] == "remake", path.isEmpty, let current = library.current {
                path = [.processing(session: current.folder)]
            }
        }
    }
}
