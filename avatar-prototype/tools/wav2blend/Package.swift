// swift-tools-version:5.9
// Command-line version of the app's audio -> blendshape path. MelSpectromConverter.swift
// and AudioProcessor.swift are symlinks to the app's own sources, so this runs the same
// code the iPhone runs; only the Core ML call and the logger are local.
import PackageDescription

let package = Package(
    name: "wav2blend",
    platforms: [.macOS(.v14)],
    dependencies: [
        .package(url: "https://github.com/dhrebeniuk/plain-pocketfft.git", exact: "0.0.9"),
        .package(url: "https://github.com/dhrebeniuk/pocketfft", exact: "0.0.1"),
    ],
    targets: [
        .executableTarget(
            name: "wav2blend",
            dependencies: [
                .product(name: "PlainPocketFFT", package: "plain-pocketfft"),
                .product(name: "PocketFFT", package: "pocketfft"),
            ]
        )
    ]
)
