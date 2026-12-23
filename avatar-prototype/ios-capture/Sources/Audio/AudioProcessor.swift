// Copied from the main app (BlendShapeAvatarVideo/AudioProcessor.swift) on 3 Dec 2026; the main app is not
// modified. Two changes, marked below: which compiled model ModelRunner loads, and (23 Dec 2026) windows as long as the
// model's input asks for, not only 16 mel frames.
//
//  AudioProcessor.swift
//  Lipsyncher
//
//  Created by Apple on 25.04.2025.
//

import AVFoundation
import Accelerate
import Foundation
import CoreML
import SwiftUI

final class ModelRunner {
    private let model: MLModel
    private let inputName: String
    private let outputName: String
    private let inputShape: [Int]
    private let inputDataType: MLMultiArrayDataType

    init?() {
        guard let url = ModelRunner.findCompiledModelURL() else {
            QALogger.error("[ML] Core ML .mlmodelc not found in bundle")
            return nil
        }
        do {
            self.model = try MLModel(contentsOf: url)
            QALogger.info("[ML] Core ML model loaded: \(url.lastPathComponent)")
        } catch {
            QALogger.error("[ML] Failed to load MLModel: \(error)")
            return nil
        }
        guard let firstInput = model.modelDescription.inputDescriptionsByName.first else {
            QALogger.error("[ML] Model has no inputs")
            return nil
        }
        self.inputName = firstInput.key
        if let mc = firstInput.value.multiArrayConstraint {
            self.inputShape = mc.shape.map { $0.intValue }
            self.inputDataType = mc.dataType
        } else {
            self.inputShape = [1, 1, 80, 16]
            self.inputDataType = .float32
        }
        if let firstOut = model.modelDescription.outputDescriptionsByName.first {
            self.outputName = firstOut.key
        } else {
            QALogger.error("[ML] Model has no outputs")
            return nil
        }
        QALogger.info("[ML] Model I/O — input=\(inputName) output=\(outputName) shape=\(inputShape)")
    }

    private static func findCompiledModelURL() -> URL? {
        if let urls = Bundle.main.urls(forResourcesWithExtension: "mlmodelc", subdirectory: nil) {
            // Changed from the main app's copy: this app also bundles the normal model, so ask for
            // the lip-sync model by name instead of taking whichever compiled model comes first.
            if let specific = urls.first(where: { $0.lastPathComponent.lowercased() == "mel2blendshape.mlmodelc" }) {
                return specific
            }
            return nil
        }
        return nil
    }

    // Added to the main app's copy: how many mel frames the model looks at (16 until 17 Dec 2026, 125 in tcb3).
    var timeColumns: Int { inputShape.filter { $0 != 80 && $0 != 1 }.first ?? 16 }

    /// Added to the main app's copy: a causal model's values for every video frame. Frame i is read at mel frame
    /// floor(i * 80 / fps) + `ahead`, the last of its window; outside the clip there is silence (the model's own
    /// KULLANIM.md, 3.2; the same as Causal in core/src/speech.cpp).
    func predict(mel: [[Double]], fps: Double, ahead: Int = 2, silence: Float = -7.5) throws -> [[Double]] {
        guard mel.count == 80, let total = mel.first?.count, total > 0, inputShape.count == 4, inputShape[1] == 80 else {
            throw NSError(domain: "ModelRunner", code: -4, userInfo: [NSLocalizedDescriptionKey: "Unexpected mel or model input \(inputShape)"])
        }
        let window = timeColumns
        let rows = mel.map { $0.map(Float.init) }
        let frames = Int(Double((total - 1) * 200) / 16000 * fps)
        return try (0..<frames).map { i in
            let last = Int(Double(i) * 80 / fps) + ahead
            let input = try MLMultiArray(shape: inputShape.map { NSNumber(value: $0) }, dataType: .float32)
            let values = input.dataPointer.bindMemory(to: Float.self, capacity: input.count)
            let band = input.strides[1].intValue, time = input.strides[2].intValue
            for m in 0..<80 {
                for t in 0..<window {
                    let column = last - (window - 1) + t
                    values[m * band + t * time] = column >= 0 && column < total ? rows[m][column] : silence
                }
            }
            let provider = try MLDictionaryFeatureProvider(dictionary: [inputName: MLFeatureValue(multiArray: input)])
            guard let out = try model.prediction(from: provider).featureValue(for: outputName)?.multiArrayValue else {
                throw NSError(domain: "ModelRunner", code: -10, userInfo: [NSLocalizedDescriptionKey: "Missing output feature \(outputName)"])
            }
            return Self.flatten(out)
        }
    }

    private func makeInputMultiArray(from chunk: [[Double]]) throws -> MLMultiArray {
        guard chunk.count == 80, let timeCount = chunk.first?.count, timeCount == 16 else {
            throw NSError(domain: "ModelRunner", code: -1, userInfo: [NSLocalizedDescriptionKey: "Expected chunk shape 80x16, got \(chunk.count)x\(chunk.first?.count ?? -1)"])
        }
        let shape = inputShape
        let dtype = inputDataType
        let array = try MLMultiArray(shape: shape.map { NSNumber(value: $0) }, dataType: dtype)
        if let melDim = shape.firstIndex(of: 80), let timeDim = shape.firstIndex(of: 16) {
            return try fillArray(array, with: chunk, melDim: melDim, timeDim: timeDim)
        } else {
            return try fillArray(array, with: chunk, melDim: 2, timeDim: 3)
        }
    }

    private func fillArray(_ array: MLMultiArray, with chunk: [[Double]], melDim: Int, timeDim: Int) throws -> MLMultiArray {
        let shape = inputShape
        let dims = shape.count
        if dims == 4 {
            for m in 0..<80 {
                for t in 0..<16 {
                    var idx = [Int](repeating: 0, count: 4)
                    idx[melDim] = m
                    idx[timeDim] = t
                    for d in 0..<4 { if d != melDim && d != timeDim { idx[d] = 0 } }
                    let nsIdx = idx.map { NSNumber(value: $0) }
                    let val = chunk[m][t]
                    switch array.dataType {
                    case .double:
                        array[nsIdx] = NSNumber(value: val)
                    default:
                        array[nsIdx] = NSNumber(value: Float(val))
                    }
                }
            }
            return array
        } else if dims == 3 {
            for m in 0..<80 {
                for t in 0..<16 {
                    var idx = [Int](repeating: 0, count: 3)
                    idx[melDim] = m
                    idx[timeDim] = t
                    let nsIdx = idx.map { NSNumber(value: $0) }
                    let val = chunk[m][t]
                    switch array.dataType {
                    case .double:
                        array[nsIdx] = NSNumber(value: val)
                    default:
                        array[nsIdx] = NSNumber(value: Float(val))
                    }
                }
            }
            return array
        } else if dims == 2 {
            let rows = shape[0]
            let cols = shape[1]
            if rows == 80 && cols == 16 {
                for m in 0..<80 { for t in 0..<16 {
                    let idx = [NSNumber(value: m), NSNumber(value: t)]
                    let val = chunk[m][t]
                    array[idx] = NSNumber(value: Float(val))
                }}
            } else if rows == 16 && cols == 80 {
                for t in 0..<16 { for m in 0..<80 {
                    let idx = [NSNumber(value: t), NSNumber(value: m)]
                    let val = chunk[m][t]
                    array[idx] = NSNumber(value: Float(val))
                }}
            } else {
                throw NSError(domain: "ModelRunner", code: -3, userInfo: [NSLocalizedDescriptionKey: "Unsupported 2D input shape: \(shape)"])
            }
            return array
        } else {
            throw NSError(domain: "ModelRunner", code: -2, userInfo: [NSLocalizedDescriptionKey: "Unsupported input rank: \(dims)"])
        }
    }

    func predict(chunks: [[[Double]]]) throws -> [[Double]] {
        var results: [[Double]] = []
        for chunk in chunks {
            let inputArr = try makeInputMultiArray(from: chunk)
            let provider = try MLDictionaryFeatureProvider(dictionary: [inputName: MLFeatureValue(multiArray: inputArr)])
            let out = try model.prediction(from: provider)
            guard let feature = out.featureValue(for: outputName) else {
                throw NSError(domain: "ModelRunner", code: -10, userInfo: [NSLocalizedDescriptionKey: "Missing output feature \(outputName)"])
            }
            if let maa = feature.multiArrayValue {
                let flat = Self.flatten(maa)
                results.append(flat)
            } else if feature.type == .dictionary, let dict = feature.dictionaryValue as? [AnyHashable: NSNumber] {
                let flat = dict.keys.sorted { "\($0)" < "\($1)" }.compactMap { dict[$0]?.doubleValue }
                results.append(flat)
            } else if feature.type == .multiArray {
                let flat = Self.flatten(feature.multiArrayValue!)
                results.append(flat)
            } else {
                print("⚠️ Unsupported output type: \(feature.type)")
                results.append([])
            }
        }
        return results
    }

    private static func flatten(_ arr: MLMultiArray) -> [Double] {
        var out: [Double] = []
        out.reserveCapacity(arr.count)
        for i in 0..<arr.count {
            out.append(arr[i].doubleValue)
        }
        return out
    }
}

  class AudioProcessor {
    var audioPlayer: AVAudioPlayer?
    let melSpecExtractor: MelSpectrogramConverter = .init()
    private func downsampleAudio(inputURL: URL, outputURL: URL, targetSampleRate: Double = 16000) async -> Bool {
        // Resample to 16kHz mono WAV using AVAudioConverter
        do {
            // Ensure fresh output path
            if FileManager.default.fileExists(atPath: outputURL.path) {
                try? FileManager.default.removeItem(at: outputURL)
            }

            let inFile = try AVAudioFile(forReading: inputURL)
            let inFormat = inFile.processingFormat
            guard let targetFormat = AVAudioFormat(commonFormat: .pcmFormatFloat32,
                                                   sampleRate: targetSampleRate,
                                                   channels: 1,
                                                   interleaved: false) else {
                print("Error: Failed to create target audio format")
                return false
            }
            guard let converter = AVAudioConverter(from: inFormat, to: targetFormat) else {
                print("Error: Could not create AVAudioConverter (\(inFormat) -> \(targetFormat))")
                return false
            }
            let outFile = try AVAudioFile(forWriting: outputURL, settings: targetFormat.settings)

            let ioBufferFrames: AVAudioFrameCount = 4096
            var inputDone = false
            while true {
                guard let outBuffer = AVAudioPCMBuffer(pcmFormat: targetFormat, frameCapacity: ioBufferFrames) else { break }
                var convError: NSError?
                let status = converter.convert(to: outBuffer, error: &convError) { inNumPackets, outStatus -> AVAudioBuffer? in
                    if inputDone {
                        outStatus.pointee = .endOfStream
                        return nil
                    }
                    guard let inBuffer = AVAudioPCMBuffer(pcmFormat: inFormat, frameCapacity: ioBufferFrames) else {
                        outStatus.pointee = .noDataNow
                        return nil
                    }
                    do {
                        try inFile.read(into: inBuffer, frameCount: ioBufferFrames)
                    } catch {
                        inputDone = true
                        outStatus.pointee = .endOfStream
                        return nil
                    }
                    if inBuffer.frameLength == 0 {
                        inputDone = true
                        outStatus.pointee = .endOfStream
                        return nil
                    }
                    outStatus.pointee = .haveData
                    return inBuffer
                }
                switch status {
                case .haveData:
                    if outBuffer.frameLength > 0 {
                        try outFile.write(from: outBuffer)
                    }
                case .endOfStream, .inputRanDry:
                    return true
                case .error:
                    if let convError = convError { print("Converter error: \(convError)") }
                    return false
                @unknown default:
                    return false
                }
            }
            return true
        } catch {
            print("Error during audio resample: \(error.localizedDescription)")
            return false
        }
    }
    func mergeMLMultiArrays(
        input1: MLMultiArray,
        input2: MLMultiArray,
        input3: MLMultiArray,
        input4: MLMultiArray
    ) throws -> MLMultiArray {
        // 1. Kontrol: Tüm girdilerin aynı şekle sahip olduğunu doğrula
        guard input1.shape == input2.shape,
              input2.shape == input3.shape,
              input3.shape == input4.shape,
              input1.shape == [1, 1, 80, 4] as [NSNumber] else {
            throw NSError(domain: "ShapeMismatch", code: 1, userInfo: [NSLocalizedDescriptionKey: "Input arrays must have the shape [1, 1, 80, 4]."])
        }
        
        // 2. Çıkış boyutlarını belirle
        let outputShape = [1, 1, 80, 16] as [NSNumber]
        let outputArray = try MLMultiArray(shape: outputShape, dataType: .float32)
        
        // 3. Veri transferi: Her bir girdiyi sırasıyla çıkışa yerleştir
        for i in 0..<80 {
            for j in 0..<4 {
                let baseIndex = i * 16 // Her satır için başlangıç indeksi
                // input1'den kopyala
                outputArray[baseIndex + j] = input1[i * 4 + j]
                // input2'den kopyala
                outputArray[baseIndex + j + 4] = input2[i * 4 + j]
                // input3'den kopyala
                outputArray[baseIndex + j + 8] = input3[i * 4 + j]
                // input4'ten kopyala
                outputArray[baseIndex + j + 12] = input4[i * 4 + j]
            }
        }
        
        return outputArray
    }

    private func createMelSpectrogram(from rawAudioData: [Double])->[[Double]]{
        return melSpecExtractor.melSpectrogram(audioData: rawAudioData)
    }

    private func extractRawAudioData(from wavFileURL: URL) -> [Double]? {
        // 1. WAV dosyasını yükle
        guard let audioFile = try? AVAudioFile(forReading: wavFileURL) else {
            print("Error: Unable to open WAV file.")
            return nil
        }

        // 2. Ses formatını belirle
        let format = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: audioFile.fileFormat.sampleRate, channels: audioFile.fileFormat.channelCount, interleaved: false)!
        let frameCapacity = AVAudioFrameCount(audioFile.length)
        guard let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: frameCapacity) else {
            print("Error: Unable to create audio buffer.")
            return nil
        }

        // 3. WAV dosyasını ses tamponuna yükle
        do {
            try audioFile.read(into: buffer)
        } catch {
            print("Error: Failed to read audio file into buffer. \(error)")
            return nil
        }

        // 4. Ses örneklerini al
        guard let channelData = buffer.floatChannelData else {
            print("Error: No audio channel data available.")
            return nil
        }

        let frameLength = Int(buffer.frameLength)
        let floatSamples = Array(UnsafeBufferPointer(start: channelData[0], count: frameLength))

        // 5. Float32 değerlerini Double olarak dönüştür
        let doubleSamples = floatSamples.map { Double($0) }

        return doubleSamples
    }
    
    
    private func splitMelSpectrogramWithPadding(_ melSpectrogram: [[Double]], chunkSize: Int) -> [[[Double]]] {
        var chunks: [[[Double]]] = [] // Sonuçları tutacak 3D array
        let numColumns = melSpectrogram[0].count // Mel spektrogramın sütun sayısı
        let numChunks = numColumns / chunkSize // Tam 16'lık parçaların sayısı
        let remainder = numColumns % chunkSize // Son kalan sütun sayısı

        // 1. Tam 16'lık parçaları ayır
        for i in 0..<numChunks {
            let start = i * chunkSize
            let end = start + chunkSize
            let chunk = melSpectrogram.map { Array($0[start..<end]) } // Her satırdan 16 sütun al
            chunks.append(chunk)
        }

        // 2. Kalan sütunları ekle ve sıfırlarla doldur
        if remainder > 0 {
            let start = numChunks * chunkSize
            var lastChunk = melSpectrogram.map { Array($0[start..<numColumns]) } // Kalan sütunları al
            let paddingColumns = chunkSize - remainder // Eksik olan sütun sayısı
            
            // Sıfır dolgu ekle
            lastChunk = lastChunk.map { row in
                row + Array(repeating: 0.0, count: paddingColumns)
            }
            
            chunks.append(lastChunk)
        }

        return chunks
    }
    private func convertChunksToMultiArray(_ chunks: [[[Double]]]) -> [MLMultiArray] {
        var multiArrays: [MLMultiArray] = []

        for chunk in chunks {
            do {
                // 1. MultiArray oluşturma (boyut: 1 × 1 × 80 × 16)
                let shape: [NSNumber] = [1, 1, NSNumber(value: chunk.count), NSNumber(value: chunk[0].count)]
                let multiArray = try MLMultiArray(shape: shape, dataType: .float32)

                // 2. Verileri doldurma
                for i in 0..<chunk.count { // Satırlar (80)
                    for j in 0..<chunk[0].count { // Sütunlar (16)
                        let index = [0, 0, NSNumber(value: i), NSNumber(value: j)]
                        multiArray[index] = NSNumber(value: Float32(chunk[i][j]))
                    }
                }

                // 3. MultiArray'i diziye ekle
                multiArrays.append(multiArray)

            } catch {
                print("Error creating MLMultiArray: \(error)")
            }
        }

        return multiArrays
    }
    
    public func createMultiArrayAudioChunk(inputURL: URL, outputURL: URL, targetSampleRate: Double = 16000) async ->[MLMultiArray] {
          let result = await downsampleAudio(inputURL: inputURL, outputURL: outputURL)
          if  !result{
              //TODO: Notification, hubx Note
              return []
          }
          guard let rawAudio = extractRawAudioData(from: outputURL) else {
              //TODO: Notification, hubx note
              return []
          }
          let melSpectrogram = createMelSpectrogram(from: rawAudio)
          let multiArrayAudio = convertChunksToMultiArray(splitMelSpectrogramWithPadding(melSpectrogram, chunkSize: 4))
        return multiArrayAudio
    }
    
    // MARK: - Public helpers for Wav2Lip-style chunking
    /// Downsamples the WAV to 16kHz mono, extracts raw audio and computes the mel spectrogram (80 x T)
    public func computeMelFromWavURL(_ wavURL: URL) async -> [[Double]]? {
        QALogger.info("[Audio] computeMel — downsample \(wavURL.lastPathComponent) → 16kHz mono")
        let tempOut = FileManager.default.temporaryDirectory.appendingPathComponent("downsampled_16k.wav")
        let ok = await downsampleAudio(inputURL: wavURL, outputURL: tempOut)
        guard ok else {
            QALogger.error("[Audio] Downsample failed")
            return nil
        }
        guard let raw = extractRawAudioData(from: tempOut) else {
            QALogger.error("[Audio] extractRawAudioData failed")
            return nil
        }
        QALogger.info("[Audio] Raw samples=\(raw.count) — building mel spectrogram")
        let mel = createMelSpectrogram(from: raw)
        if mel != nil {
            QALogger.info("[Audio] Mel spectrogram OK")
        }
        return mel
    }

    /// Chunks mel spectrogram using FPS-based indexing:
    /// mel_idx_multiplier = 80.0 / fps
    /// start_idx = int(i * mel_idx_multiplier)
    /// windows of size `melStepSize` (default 16) over time dimension
    /// Returns array of chunks, each 80 x melStepSize
    public func chunkMelForFPS(mel: [[Double]], fps: Double, melStepSize: Int = 16) -> [[[Double]]] {
        guard !mel.isEmpty, !mel[0].isEmpty, fps > 0 else { return [] }
        let melFrames = mel[0].count
        let melIdxMultiplier = 80.0 / fps
        var i = 0
        var chunks: [[[Double]]] = []
        while true {
            let startIdx = Int(Double(i) * melIdxMultiplier)
            if startIdx + melStepSize > melFrames {
                let start = max(0, melFrames - melStepSize)
                let chunk = mel.map { row in Array(row[start..<melFrames]) }
                chunks.append(chunk)
                break
            }
            let endIdx = startIdx + melStepSize
            let chunk = mel.map { row in Array(row[startIdx..<endIdx]) }
            chunks.append(chunk)
            i += 1
        }
        QALogger.info("[Audio] chunkMelForFPS — \(chunks.count) chunks @ \(fps) fps")
        return chunks
    }
    
}
