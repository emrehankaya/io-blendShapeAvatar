// Converts an avatar USDZ into the .scn format the iOS app bundles
// (the same thing Xcode's "Export as SceneKit scene" does).
//
//   swift tools/usdz_to_scn.swift avatar.usdz avatar.scn
import SceneKit

let args = CommandLine.arguments
guard args.count >= 3 else { print("usage: usdz_to_scn.swift <in.usdz> <out.scn>"); exit(1) }
guard let scene = try? SCNScene(url: URL(fileURLWithPath: args[1]), options: nil) else { print("FAILED to load"); exit(1) }
let ok = scene.write(to: URL(fileURLWithPath: args[2]), options: nil, delegate: nil, progressHandler: nil)
print(ok ? "wrote \(args[2])" : "FAILED to write")
exit(ok ? 0 : 1)
