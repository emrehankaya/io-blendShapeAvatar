// Copied unchanged from the main app (BlendShapeAvatarVideo/MelSpectromConverter.swift) on 3 Dec 2026.
//
//  MelSpectromConverter.swift
//  Lipsyncher
//
//  Created by Apple on 25.04.2025.
//

import Accelerate
import Foundation
import PlainPocketFFTOBJC

enum NormalizationType {
    case none
    case slaney
    case norm(Float)
}
/// Audio configuration parameters matching Python implementation
struct SpectrogramConfig {
    let sampleRate: Double = 16000
    let nFft: Int = 800
    let hopSize: Int = 200
    let winSize: Int = 800
    let numMels: Int = 80
    let fMin: Double = 55
    let fMax: Double = 7600
    let preemphasis: Double = 0.97
    let minLevelDb: Double = -100
    let refLevelDb: Double = 20
    let allowClippingInNormalization: Bool = true
    let symmetricMels: Bool = true
    let maxAbsValue: Double = 7.5
    let signalNormalization: Bool = true
    
    func printConfig() {
        print("Audio Configuration:")
        print("Sample Rate: \(sampleRate)")
        print("FFT size: \(nFft)")
        print("Window size: \(winSize)")
        print("Hop size: \(hopSize)")
        print("Number of mels: \(numMels)")
    }
}

class MelSpectrogramConverter{
    private let config: SpectrogramConfig
        private var melBasis: UnsafeMutablePointer<Double>
        private var window: [Double]  // Changed to Double
        private var preemphasisFilter: vDSP.Biquad<Double>  // Changed to Double
        
        // Change buffers to Double
        private var preemphasizedBuffer: [Double] = []
        private var processBuffer: [Double] = []
        private var frameBuffer: [Double] = []
        private var magnitudeBuffer: UnsafeMutablePointer<Double>?
        private var melSpecBuffer: UnsafeMutablePointer<Double>?
        private var magnitudeBufferCapacity: Int = 0
        private var melSpecBufferCapacity: Int = 0


    
    init(config: SpectrogramConfig = SpectrogramConfig()) {
        self.config = config
        guard let filter = vDSP.Biquad<Double>(
                    coefficients: [1.0, -config.preemphasis, 0.0, 0.0, 0.0],
                    channelCount: 1,
                    sectionCount: 1,
                    ofType: Double.self) else {
                    fatalError("Failed to create filter setup")
                }
        self.preemphasisFilter = filter
                
        self.window = [Double](repeating: 0.0, count: config.winSize)
        var windowFloat = [Float](repeating: 0.0, count: config.winSize)
        windowFloat = vDSP.window(ofType: Float.self,
                                    usingSequence: .hanningDenormalized,
                                    count: config.winSize,
                                    isHalfWindow: false)
        vDSP.convertElements(of: windowFloat, to: &self.window)
                
        
        let melBasisSize = config.numMels * (config.nFft / 2 + 1)
        self.melBasis = .allocate(capacity: melBasisSize)
        initializeMelBasis()
        self.frameBuffer = [Double](repeating: 0.0, count: config.nFft)
    }
    deinit {
        melBasis.deallocate()
        magnitudeBuffer?.deallocate()
        melSpecBuffer?.deallocate()
    }
    private func initializeMelBasis() {
        let filters = melFilter(sampleRate: Float(config.sampleRate), nFft: config.nFft, nMels: config.numMels, fMin: Float(config.fMin), fMax: Float(config.fMax))
        let numBins = config.nFft / 2 + 1
        for i in 0..<config.numMels{
            for j in 0..<numBins{
                melBasis[i * numBins + j] = Double(filters[i][j])
        }
        }
    }
    
    func melSpectrogram(audioData: [Double]) -> [[Double]] {
        let numFrames = 1 + (audioData.count) / config.hopSize
        let fftBins = config.nFft / 2 + 1
                
        // Resize buffers if needed
        if preemphasizedBuffer.count < audioData.count {
            preemphasizedBuffer = [Double](repeating: 0.0, count: audioData.count)
        }
        if processBuffer.count < audioData.count + config.nFft {
            processBuffer = [Double](repeating: 0.0, count: audioData.count + config.nFft)
        }
        
        // Apply preemphasis directly on Double data
        var filter = self.preemphasisFilter
        filter.apply(input: audioData, output: &preemphasizedBuffer)
        self.preemphasisFilter = filter
                
        vDSP.clear(&processBuffer)
        processBuffer.withUnsafeMutableBufferPointer { buffer in
            buffer.baseAddress!.advanced(by: config.nFft / 2)
                .initialize(from: preemphasizedBuffer, count: audioData.count)
        }
        
        // Allocate (or reallocate) the magnitude and mel–spectrogram buffers if needed.
        let requiredMagnitudeCapacity = numFrames * fftBins
        if magnitudeBuffer == nil || requiredMagnitudeCapacity > magnitudeBufferCapacity {
            magnitudeBuffer?.deallocate()
            magnitudeBuffer = .allocate(capacity: requiredMagnitudeCapacity)
            magnitudeBufferCapacity = requiredMagnitudeCapacity
        }
        let requiredMelSpecCapacity = config.numMels * numFrames
        if melSpecBuffer == nil || requiredMelSpecCapacity > melSpecBufferCapacity {
            melSpecBuffer?.deallocate()
            melSpecBuffer = .allocate(capacity: requiredMelSpecCapacity)
            melSpecBufferCapacity = requiredMelSpecCapacity
        }
        
        // Process frames
        processFrames(numFrames: numFrames, fftBins: fftBins)
        
        // Apply mel filtering
        applyMelFiltering(numFrames: numFrames, fftBins: fftBins)
        
        // Convert to dB scale and normalize
        let result = finalizeSpectrogram(numFrames: numFrames)
        
        return result
    }
    private func processFrames(numFrames: Int, fftBins: Int) {
        for i in 0..<numFrames {
            let hopStart = i * config.hopSize
            
            // Apply window function
            vDSP.multiply(processBuffer[hopStart..<(hopStart + config.nFft)],
                         window,
                         result: &frameBuffer)
            
            // Compute FFT magnitude
            let mag = stftMag(samples: &frameBuffer)
            
            // Store magnitudes
            vDSP_mmovD(mag, &(magnitudeBuffer![i]), 1, vDSP_Length(fftBins), 1, vDSP_Length(numFrames))
        }
    }
    private func applyMelFiltering(numFrames: Int, fftBins: Int) {
        vDSP_mmulD(melBasis,
                   vDSP_Stride(1),
                   magnitudeBuffer!,
                   vDSP_Stride(1),
                   melSpecBuffer!,
                   vDSP_Stride(1),
                   vDSP_Length(config.numMels),
                   vDSP_Length(numFrames),
                   vDSP_Length(fftBins))
    }
    
    private func finalizeSpectrogram(numFrames: Int) -> [[Double]] {
            // Convert to dB scale
            let count = config.numMels * numFrames
            let minLevel = exp(config.minLevelDb / 20.0 * log(10.0))
            
            // Process in chunks for better cache utilization
            let chunkSize = 1024
            for start in stride(from: 0, to: count, by: chunkSize) {
                let end = min(start + chunkSize, count)
                for i in start..<end {
                    let value = max(minLevel, melSpecBuffer![i])
                    melSpecBuffer![i] = 20.0 * log10(value) - config.refLevelDb
                }
            }
            
            // Convert to 2D array and normalize
            var result = [[Double]](repeating: [Double](repeating: 0.0, count: numFrames),
                                  count: config.numMels)
            
            if config.signalNormalization {
                for i in 0..<config.numMels {
                    // Extract row
                    var row = [Double](repeating: 0.0, count: numFrames)
                    for j in 0..<numFrames {
                        row[j] = melSpecBuffer![i * numFrames + j]
                    }
                    
                    // Normalize row
                    result[i] = normalize(row)
                }
            } else {
                for i in 0..<config.numMels {
                    for j in 0..<numFrames {
                        result[i][j] = melSpecBuffer![i * numFrames + j]
                    }
                }
            }
            
            return result
    }


    func stftMag( samples: inout [Double])->[Double]{
        
        let fftBins = config.nFft / 2 + 1
        var resultRaw = [Double](repeating: 0.0, count: fftBins  * 2)

        resultRaw.withUnsafeMutableBytes { destinationData -> Void in
            let destinationDoubleData = destinationData.bindMemory(to: Double.self).baseAddress
            samples.withUnsafeMutableBytes { (flatData) -> Void in
                let sourceDoubleData = flatData.bindMemory(to: Double.self).baseAddress
                execute_real_forward(sourceDoubleData, destinationDoubleData, npy_intp(Int32(1)), npy_intp(Int32(config.nFft)), 1)
            }
        }
        // Process real and imaginary parts
        var magnitudesSquared = [Double](repeating: 0.0, count: fftBins)

        // Compute magnitudes using direct array access and vDSP
        resultRaw.withUnsafeMutableBytes { rawPtr in
            let doublePtr = rawPtr.bindMemory(to: Double.self).baseAddress!
            
            // Create split complex view of the data
            var splitComplex = DSPDoubleSplitComplex(
                realp: doublePtr,
                imagp: doublePtr.advanced(by: 1)
            )
            
            // Calculate magnitudes
            vDSP_zvmagsD(&splitComplex, 2, &magnitudesSquared, 1, vDSP_Length(fftBins))
        }

        // Take square root and convert to Float in one step
        vForce.sqrt(magnitudesSquared, result: &magnitudesSquared)
        return magnitudesSquared
        
    }
  private func melFilter(
        sampleRate: Float,
        nFft: Int,
        nMels: Int = 128,
        fMin: Float = 0.0,
        fMax: Float? = nil,
        htk: Bool = false,
        normalization: NormalizationType = .slaney
    ) -> [[Float]] {
        let fMax = fMax ?? sampleRate / 2.0
        // Initialize the weights
        let nFreqs = 1 + nFft / 2
        var weights = [[Float]](repeating: [Float](repeating: 0.0, count: nFreqs), count: nMels)
        
        // Center frequencies of FFT bins
        let fftFreqs = getFftFrequencies(sampleRate: sampleRate, nFft: nFft)
                
        // Center frequencies of mel bands - uniformly spaced between limits
        let melFreqs = getMelFrequencies(
            nMels: nMels + 2,
            fMin: fMin,
            fMax: fMax,
            htk: htk
        )
        
        // Compute frequency differences for interpolation
        let fdiff = zip(melFreqs[1...], melFreqs[..<(melFreqs.count-1)]).map(-)
        
        // Create triangular filters
        for i in 0..<nMels {
            for j in 0..<nFreqs {
                let freq = fftFreqs[j]
                
                // Lower and upper slopes
                let lowerSlope = (freq - melFreqs[i]) / fdiff[i]
                let upperSlope = (melFreqs[i + 2] - freq) / fdiff[i + 1]
                
                // Combine with clip to create triangular filter
                weights[i][j] = max(0.0, min(lowerSlope, upperSlope))
            }
        }
        
        // Apply normalization if requested
        switch normalization {
        case .slaney:
            // Slaney-style mel normalization
            for i in 0..<nMels {
                let enorm = 2.0 / (melFreqs[i + 2] - melFreqs[i])
                weights[i] = weights[i].map { $0 * enorm }
            }
            
        case .norm(let p):
            // L-p normalization
            weights = normalizeRows(weights, p: p)
            
        case .none:
            break
        }
        
        // Verify we don't have empty filters
        let hasEmptyFilter = weights.contains { row in
            row.allSatisfy { $0 == 0.0 }
        }
        
        if hasEmptyFilter {
            print("Warning: Empty filters detected in mel frequency basis. " +
                  "Some channels will produce empty responses. " +
                  "Try increasing your sampling rate (and fMax) or reducing nMels.")
        }
        
        return weights
    }
    /// Get center frequencies of FFT bins
    private func getFftFrequencies(sampleRate: Float, nFft: Int) -> [Float] {
        return (0...(nFft/2)).map { bin in
            Float(bin) * sampleRate / Float(nFft)
        }
    }
    private func hzToMel(_ frequencies: [Float], htk: Bool = false) -> [Float] {
            if frequencies.isEmpty {
                return []
            }
            
            var result = [Float](repeating: 0.0, count: frequencies.count)
            
            if htk {
                // HTK formula: mel = 2595.0 * log10(1.0 + f/700.0)
                // Optimize using vDSP for vectorized operations
                vDSP_vsmul(frequencies, 1, [Float(1.0 / 700.0)], &result, 1, vDSP_Length(frequencies.count))
                
                let ones = [Float](repeating: 1.0, count: frequencies.count)
                vDSP_vadd(result, 1, ones, 1, &result, 1, vDSP_Length(frequencies.count))
                
                // Apply log10 using vForce
                vForce.log10(result, result: &result)
                vDSP_vsmul(result, 1, [2595.0], &result, 1, vDSP_Length(frequencies.count))
                
                return result
            }
            
            // Slaney formula with linear and logarithmic regions
            let fMin: Float = 0.0
            let fSp: Float = 200.0 / 3.0
            let minLogHz: Float = 1000.0
            let minLogMel: Float = (minLogHz - fMin) / fSp
            let logStep: Float = Float(log(6.4)) / 27.0
            
            // Process each frequency
            for i in 0..<frequencies.count {
                let f = frequencies[i]
                
                if f >= minLogHz {
                    // Logarithmic region
                    result[i] = minLogMel + log(f / minLogHz) / logStep
                } else {
                    // Linear region
                    result[i] = (f - fMin) / fSp
                }
            }
            
            return result
        }
    
    private func melToHz(_ mels: [Float], htk: Bool = false) -> [Float] {
        if mels.isEmpty {
            return []
        }
        
        var frequencies = [Float](repeating: 0.0, count: mels.count)
        
        if htk {
            // HTK formula: f = 700 * (10^(mel/2595) - 1)
            
            // Step 1: mel/2595
            vDSP_vsmul(mels, 1, [Float(1.0 / 2595.0)], &frequencies, 1, vDSP_Length(mels.count))
            
            // Step 2: 10^(mel/2595)
            var temp = [Float](repeating: 0.0, count: mels.count)
            vForce.exp(frequencies, result: &temp)
            
            // Step 3: 10^(mel/2595) - 1
            let ones = [Float](repeating: 1.0, count: mels.count)
            vDSP_vsub(ones, 1, temp, 1, &frequencies, 1, vDSP_Length(mels.count))
            
            // Step 4: 700 * (10^(mel/2595) - 1)
            vDSP_vsmul(frequencies, 1, [-700.0], &frequencies, 1, vDSP_Length(mels.count))
            
            return frequencies
        }
        
        // Slaney formula with linear and logarithmic regions
        let fMin: Float = 0.0
        let fSp: Float = 200.0 / 3.0
        let minLogHz: Float = 1000.0
        let minLogMel: Float = (minLogHz - fMin) / fSp
        let logStep: Float = Float(log(6.4)) / 27.0
        
        // Process each mel value
        for i in 0..<mels.count {
            let mel = mels[i]
            
            if mel >= minLogMel {
                // Logarithmic region
                frequencies[i] = minLogHz * exp(logStep * (mel - minLogMel))
            } else {
                // Linear region
                frequencies[i] = fMin + fSp * mel
            }
        }
        
        return frequencies
    }
    /// Get uniformly spaced frequencies in Mel scale
    private func getMelFrequencies(
        nMels: Int,
        fMin: Float,
        fMax: Float,
        htk: Bool
    ) -> [Float] {
        let minMel = hzToMel([fMin], htk: htk)[0]
        let maxMel = hzToMel([fMax], htk: htk)[0]
        
        let melPoints = (0..<nMels).map { i in
            minMel + (Float(i) * (maxMel - minMel) / Float(nMels - 1))
        }
        
        return melToHz(melPoints, htk: htk)
    }
    /// Normalize rows of a matrix to have unit p-norm
    private func normalizeRows(_ matrix: [[Float]], p: Float) -> [[Float]] {
        return matrix.map { row in
            let norm = row.map { pow(abs($0), p) }.reduce(0, +).magnitude
            guard norm > 0 else { return row }
            return row.map { $0 / norm }
        }
    }
    func normalize(_ S: [Double]) -> [Double] {
        guard !S.isEmpty else { return [] }
        var result = [Double](repeating: 0.0, count: S.count)
        
        if config.allowClippingInNormalization {
            if config.symmetricMels {
                // (2 * max_abs_value) * ((S - min_level_db) / (-min_level_db)) - max_abs_value
                
                // Step 1: S - min_level_db
                vDSP_vsaddD(S, 1, [-config.minLevelDb], &result, 1, vDSP_Length(S.count))
                
                // Step 2: Divide by -min_level_db
                vDSP_vsmulD(result, 1, [-1.0 / config.minLevelDb], &result, 1, vDSP_Length(S.count))
                
                // Step 3: Multiply by (2 * max_abs_value)
                vDSP_vsmulD(result, 1, [2.0 * config.maxAbsValue], &result, 1, vDSP_Length(S.count))
                
                // Step 4: Subtract max_abs_value
                vDSP_vsaddD(result, 1, [-config.maxAbsValue], &result, 1, vDSP_Length(S.count))
                
                // Step 5: Clip to [-max_abs_value, max_abs_value]
                var upperBound = config.maxAbsValue
                var lowerBound = -config.maxAbsValue
                vDSP_vclipD(result, 1, &lowerBound, &upperBound, &result, 1, vDSP_Length(S.count))
                
            } else {
                // max_abs_value * ((S - min_level_db) / (-min_level_db))
                
                // Step 1: S - min_level_db
                vDSP_vsaddD(S, 1, [-config.minLevelDb], &result, 1, vDSP_Length(S.count))
                
                // Step 2: Divide by -min_level_db
                vDSP_vsmulD(result, 1, [-1.0 / config.minLevelDb], &result, 1, vDSP_Length(S.count))
                
                // Step 3: Multiply by max_abs_value
                vDSP_vsmulD(result, 1, [config.maxAbsValue], &result, 1, vDSP_Length(S.count))
                
                // Step 4: Clip to [0, max_abs_value]
                var upperBound = config.maxAbsValue
                var lowerBound: Double = 0.0
                vDSP_vclipD(result, 1, &lowerBound, &upperBound, &result, 1, vDSP_Length(S.count))
            }
            
            return result
        }
        
        // Validate input when not allowing clipping
        var maxVal: Double = 0.0
        var minVal: Double = 0.0
        vDSP_maxvD(S, 1, &maxVal, vDSP_Length(S.count))
        vDSP_minvD(S, 1, &minVal, vDSP_Length(S.count))
        
        if config.symmetricMels {
            // (2 * max_abs_value) * ((S - min_level_db) / (-min_level_db)) - max_abs_value
            
            // Step 1: S - min_level_db
            vDSP_vsaddD(S, 1, [-config.minLevelDb], &result, 1, vDSP_Length(S.count))
            
            // Step 2: Divide by -min_level_db
            vDSP_vsmulD(result, 1, [-1.0 / config.minLevelDb], &result, 1, vDSP_Length(S.count))
            
            // Step 3: Multiply by (2 * max_abs_value)
            vDSP_vsmulD(result, 1, [2.0 * config.maxAbsValue], &result, 1, vDSP_Length(S.count))
            
            // Step 4: Subtract max_abs_value
            vDSP_vsaddD(result, 1, [-config.maxAbsValue], &result, 1, vDSP_Length(S.count))
            
        } else {
            // max_abs_value * ((S - min_level_db) / (-min_level_db))
            
            // Step 1: S - min_level_db
            vDSP_vsaddD(S, 1, [-config.minLevelDb], &result, 1, vDSP_Length(S.count))
            
            // Step 2: Divide by -min_level_db
            vDSP_vsmulD(result, 1, [-1.0 / config.minLevelDb], &result, 1, vDSP_Length(S.count))
            
            // Step 3: Multiply by max_abs_value
            vDSP_vsmulD(result, 1, [config.maxAbsValue], &result, 1, vDSP_Length(S.count))
        }
        
        return result
    }
}
