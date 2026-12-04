// wav2blend <model.mlpackage> <blendshape_names.json> <in.wav> <out.json> [fps=30] [jawGain=10]
//
// WAV -> 16 kHz mel spectrogram -> Core ML model -> one row of blendshape scores per video frame.
// Frame i covers audio time [i/fps, (i+1)/fps), the same indexing the app uses while playing.
import CoreML
import Foundation

struct Names: Decodable { let blendshape_names: [String] }
struct Output: Encodable {
    let wav: String
    let fps: Double
    let jaw_gain: Double
    let blendshape_names: [String]
    let blendshape_scores: [[Double]]   // as the app applies them (jawOpen multiplied by jaw_gain)
    let model_scores: [[Double]]        // straight from the model
}

func fail(_ message: String) -> Never {
    FileHandle.standardError.write((message + "\n").data(using: .utf8)!)
    exit(1)
}

let args = CommandLine.arguments
guard args.count >= 5 else { fail("usage: wav2blend <model.mlpackage> <blendshape_names.json> <in.wav> <out.json> [fps=30] [jawGain=10]") }
let fps = args.count > 5 ? (Double(args[5]) ?? 30) : 30
let jawGain = args.count > 6 ? (Double(args[6]) ?? 10) : 10
let wavURL = URL(fileURLWithPath: args[3])

guard let namesData = try? Data(contentsOf: URL(fileURLWithPath: args[2])),
      let names = try? JSONDecoder().decode(Names.self, from: namesData).blendshape_names else { fail("cannot read \(args[2])") }
guard let compiled = try? await MLModel.compileModel(at: URL(fileURLWithPath: args[1])),
      let model = try? MLModel(contentsOf: compiled) else { fail("cannot load the Core ML model at \(args[1])") }
guard let (inputName, inputDesc) = model.modelDescription.inputDescriptionsByName.first,
      let outputName = model.modelDescription.outputDescriptionsByName.first?.key,
      let constraint = inputDesc.multiArrayConstraint else { fail("unexpected model inputs/outputs") }
let shape = constraint.shape.map { $0.intValue }
guard let melDim = shape.firstIndex(of: 80), let timeDim = shape.firstIndex(of: 16) else { fail("model input shape \(shape) is not 80 x 16") }

let processor = AudioProcessor()
guard let mel = await processor.computeMelFromWavURL(wavURL) else { fail("mel spectrogram failed for \(args[3])") }
let chunks = processor.chunkMelForFPS(mel: mel, fps: fps, melStepSize: 16)

var raw: [[Double]] = []
for chunk in chunks {
    guard let input = try? MLMultiArray(shape: shape.map { NSNumber(value: $0) }, dataType: constraint.dataType) else { fail("cannot allocate model input") }
    var index = [Int](repeating: 0, count: shape.count)
    for m in 0..<80 {
        for t in 0..<16 {
            index[melDim] = m
            index[timeDim] = t
            input[index.map { NSNumber(value: $0) }] = NSNumber(value: Float(chunk[m][t]))
        }
    }
    guard let provider = try? MLDictionaryFeatureProvider(dictionary: [inputName: MLFeatureValue(multiArray: input)]),
          let result = try? model.prediction(from: provider),
          let values = result.featureValue(for: outputName)?.multiArrayValue else { fail("prediction failed") }
    raw.append((0..<values.count).map { values[$0].doubleValue })
}

// The app multiplies jawOpen before applying the weights (ContentView.applyMultipliers).
let jaw = names.firstIndex { $0.lowercased() == "jawopen" }
let applied = raw.map { row -> [Double] in
    var r = row
    if let j = jaw, j < r.count { r[j] *= jawGain }
    return r
}
let out = Output(wav: wavURL.lastPathComponent, fps: fps, jaw_gain: jawGain, blendshape_names: names,
                 blendshape_scores: applied, model_scores: raw)
let encoder = JSONEncoder()
guard let data = try? encoder.encode(out), (try? data.write(to: URL(fileURLWithPath: args[4]))) != nil else { fail("cannot write \(args[4])") }
print("frames=\(raw.count) channels=\(raw.first?.count ?? 0) names=\(names.count) mel=\(mel.count)x\(mel.first?.count ?? 0)")
