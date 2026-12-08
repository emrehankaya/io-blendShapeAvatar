// Turns a speech clip into blendshape weights (as the phone apps do), on the Mac, with the Swift
// writing of the shared code. Swift twin of core/tools/speech_cli.cpp.
//
//   speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt]
//
// out.pack: model_scores [frames, model width], avatar_frames [frames, avatar width], mel [80, mel
// frames], and what the layered controller (Controller.swift) gives with this take as its
// speech layer and blinks on top: control_times [n], control_clip_times [n], control_weights
// [n, avatar width]; the same clip handed over as a stream (stream_frames); the WAV as it was read
// (wav_samples, wav_rate). Compare with tools/compare_speech.py; tests/run.py runs it on its own clips.
//
// The program checks itself as it goes: the streamed clip must give the take's frames exactly, no
// frame may wait longer than the stream's stated look-ahead, and a controller fed a few frames at a
// time must agree with one given the whole clip. If any of that fails it says so and exits with 3.
import Dispatch
import Foundation

private func say(_ format: String, _ arguments: CVarArg...) { print(String(format: format, arguments: arguments)) }

private func complain(_ line: String) { fputs(line + "\n", stderr) }

private func complain(_ format: String, _ arguments: CVarArg...) { complain(String(format: format, arguments: arguments)) }

/// What went wrong, no longer than the C++ program's 256 bytes for it.
private func message(_ error: Error) -> String {
    let text = (error as? CoreError)?.message ?? "\(error)"
    return String(decoding: Array(text.utf8.prefix(255)), as: UTF8.self)
}

private func seconds(since t: UInt64) -> Double { Double(DispatchTime.now().uptimeNanoseconds - t) / 1e9 }

/// A file's lines that are not empty, as they are (std::getline).
private func plainLines(_ path: String) -> [String] {
    guard let data = FileManager.default.contents(atPath: path) else { return [] }
    return data.split(separator: 10, omittingEmptySubsequences: true).map { String(decoding: $0, as: UTF8.self) }
}

/// The first two numbers of a file (rig.txt), read as the C++ reads them from a stream: the characters that can
/// belong to a number are gathered, and all of them must make one. nil when there are not two.
private func twoNumbers(_ path: String) -> (Double, Double)? {
    guard let data = FileManager.default.contents(atPath: path) else { return nil }
    let text = [UInt8](data)
    var at = 0
    func upper(_ c: UInt8) -> UInt8 { c >= 97 && c <= 122 ? c - 32 : c }
    func number() -> Double? {
        while at < text.count && (text[at] == 32 || (text[at] >= 9 && text[at] <= 13)) { at += 1 }
        var digits: [CChar] = []
        var inUnits = true
        var exponent: UInt8 = 69        // 'E'; 'P' after an x
        while at < text.count {
            let c = text[at]
            if c == 46 {
                if !inUnits { break }
                inUnits = false
            } else {
                let ofNumber = (c >= 48 && c <= 57) || (c >= 97 && c <= 102) || (c >= 65 && c <= 70) || c == 120 || c == 88 || c == 43 || c == 45 || c == 112 || c == 80
                if !ofNumber { break }
                if c == 43 || c == 45 {
                    if !(digits.isEmpty || upper(UInt8(bitPattern: digits[digits.count - 1])) == upper(exponent)) { break }
                } else if c == 120 || c == 88 {
                    exponent = 80
                } else if upper(c) == exponent {
                    exponent = exponent + 32
                    inUnits = false
                }
            }
            digits.append(CChar(bitPattern: c))
            at += 1
        }
        if digits.isEmpty { return nil }
        let count = digits.count
        digits.append(0)
        var used = 0
        errno = 0
        let value = digits.withUnsafeBufferPointer { p -> Double in
            var end: UnsafeMutablePointer<CChar>? = nil
            let v = strtod(p.baseAddress!, &end)
            if let end = end { used = UnsafePointer(end) - p.baseAddress! }
            return v
        }
        return used == count && errno != ERANGE ? value : nil
    }
    guard let first = number(), let second = number() else { return nil }
    return (first, second)
}

private func run() -> Int32 {
    let argv = CommandLine.arguments
    let argc = argv.count
    if argc < 5 {
        complain("usage: speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt]")
        return 2
    }
    let model: SpeechModel
    do {
        model = try SpeechModel(packPath: argv[1])
    } catch {
        complain("error: " + message(error))
        return 1
    }
    var options = SpeechOptions()
    func given(_ i: Int) -> Bool { argc > i && argv[i] != "-" }
    if argc > 7 { options.configPath = argv[7] }
    if given(6) {
        guard let rig = twoNumbers(argv[6]) else {
            complain("error: cannot read two numbers from " + argv[6])
            return 1
        }
        options.jawMMPerUnit = rig.0
        options.sealRatio = rig.1
    }
    var failures = 0
    let take: SpeechTake
    do {
        take = try speechFromWav(model: model, wavPath: argv[2], closuresJSONPath: given(5) ? argv[5] : nil, avatarNamesPath: argv[3], options: options)
    } catch {
        complain("error: " + message(error))
        return 1
    }
    var out = Pack()
    let frames = take.frameCount
    out["model_scores"] = PackArray.floats([frames, take.modelWidth], take.modelScores)
    out["avatar_frames"] = PackArray.floats([frames, take.avatarWidth], take.avatarFrames)
    out["mel"] = PackArray.floats([80, take.melFrames], take.mel)
    let speech = FaceLayers.speechLayer, live = FaceLayers.liveLayer
    // The controller as the apps use it: the take as a clip that starts 0.5 s in, blinks on top,
    // looked at 60 times a second (a quarter of a refresh off the frame boundaries, so rounding
    // cannot decide which frame a moment belongs to) until a second after the clip has ended.
    do {
        let names = plainLines(argv[3])
        var c = FaceLayers.face(shapeNames: names)
        c.setClip(speech, frames: take.avatarFrames, frameCount: take.frameCount, fps: options.fps)
        let length = Double(take.frameCount) / options.fps
        var times: [Float] = [], clipTimes: [Float] = [], weights: [Float] = []
        var row = [Float](repeating: 0, count: names.count)
        // A weight by its shape's number; 0 for a shape the avatar does not have (the check then fails by the number itself).
        func value(_ row: [Float], _ i: Int) -> Float { i >= 0 && i < row.count ? row[i] : 0 }
        var i = 0
        while Double(i) / 60.0 < length + 1.5 {
            let now = (Double(i) + 0.25) / 60.0
            var heard = now - 0.5
            if heard < 0 || heard >= length { heard = -1 }
            c.setClipTime(speech, seconds: heard)
            c.evaluate(now: now, into: &row)
            times.append(Float(now))
            clipTimes.append(Float(heard))
            weights.append(contentsOf: row)
            i += 1
        }

        // The live layer: a "tracker" that reports, 30 times a second and in ARKit's spelling, a jaw that
        // opens and closes and a wink of the person's left eye, from 1 s to 3 s; the avatar mirrors it.
        // Looked at 60 times a second for 4.5 s, with nothing playing.
        do {
            c = FaceLayers.face(shapeNames: names)
            let tracked = ["jawOpen", "eyeBlink_L", "mouthSmile_R", "noSuchShape"]
            var liveTimes: [Float] = [], liveWeights: [Float] = [], liveActivity: [Float] = []
            for i in 0..<270 {
                let now = (Double(i) + 0.25) / 60.0
                if now >= 1 && now < 3 && i % 2 == 0 {
                    let fed: [Float] = [Float(0.5 + 0.5 * sin(now * 6)), 1.0, 0.4, 0.9]
                    c.setLive(live, names: tracked, values: fed, mirror: true)
                }
                c.evaluate(now: now, into: &row)
                liveTimes.append(Float(now))
                liveActivity.append(c.liveActivity(live))
                liveWeights.append(contentsOf: row)
            }
            // The same tracker with the person's face at rest measured first: a jaw that rests at 0.2 and the
            // person's left eye at 0.1. Held at rest the avatar must rest; half-way between rest and full it must be
            // half-way; full must stay full; and the rest belongs to the mirrored side like the values do.
            do {
                c = FaceLayers.face(shapeNames: names)
                let restNames = ["jawOpen", "eyeBlink_L"]
                let restValues: [Float] = [0.2, 0.1]
                c.setLiveRest(live, names: restNames, values: restValues, mirror: true)
                let jaw = c.shapeIndex("jawOpen"), right = c.shapeIndex("eyeBlinkRight"), left = c.shapeIndex("eyeBlinkLeft")
                let cases: [[Float]] = [[0.2, 0.1, 0.0, 0.0], [0.6, 0.55, 0.5, 0.5], [1.0, 1.0, 1.0, 1.0], [0.05, 0.0, 0.0, 0.0]]
                var now = 0.0, worst = 0.0
                for one in cases {
                    for _ in 0..<90 {               // a second and a half of the same measurement, for the smoothing to settle
                        now += 1 / 60.0
                        let fed: [Float] = [one[0], one[1]]
                        c.setLive(live, names: restNames, values: fed, mirror: true)
                        c.evaluate(now: now, into: &row)
                    }
                    worst = max(worst, Double(abs(value(row, jaw) - one[2])))
                    worst = max(worst, Double(abs(value(row, right) - one[3])))
                    worst = max(worst, Double(value(row, left)))        // nothing was said about the person's right eye
                }
                say("live layer with a measured rest: largest difference from the expected weights %.3g", worst)
                if jaw < 0 || right < 0 || left < 0 || worst > 1e-4 {
                    complain("SELF-CHECK FAILED: the live layer does not count from the measured rest (%.3g)", worst)
                    failures += 1
                }
            }
            // Lids with a gain, for a tracker whose blink stops well short of 1 for a shut eye: counted from the rest,
            // multiplied, and never past shut; a jaw with a gain may pass 1.
            do {
                c = FaceLayers.face(shapeNames: names)
                let lidNames = ["eyeBlink_L", "eyeBlink_R", "jawOpen"]
                let lidRest: [Float] = [0.18, 0.18, 0.0], lidGains: [Float] = [2.4, 2.4, 1.5]
                c.setLiveRest(live, names: lidNames, values: lidRest, mirror: true)
                c.setLiveGains(live, names: lidNames, gains: lidGains, mirror: true)
                let jaw = c.shapeIndex("jawOpen"), right = c.shapeIndex("eyeBlinkRight"), left = c.shapeIndex("eyeBlinkLeft")
                // fed: the person's left lid, right lid, jaw; expected: the avatar's right lid, left lid, jaw
                let cases: [[Float]] = [[0.18, 0.18, 0.0, 0.0, 0.0, 0.0], [0.385, 0.18, 0.5, 0.6, 0.0, 0.75],
                                        [0.6, 0.53, 1.0, 1.0, 1.0, 1.5], [1.0, 0.1, 0.2, 1.0, 0.0, 0.3]]
                var now = 0.0, worst = 0.0
                for one in cases {
                    for _ in 0..<90 {
                        now += 1 / 60.0
                        let fed: [Float] = [one[0], one[1], one[2]]
                        c.setLive(live, names: lidNames, values: fed, mirror: true)
                        c.evaluate(now: now, into: &row)
                    }
                    worst = max(worst, Double(abs(value(row, right) - one[3])))
                    worst = max(worst, Double(abs(value(row, left) - one[4])))
                    worst = max(worst, Double(abs(value(row, jaw) - one[5])))
                }
                say("live layer's lids with a gain (never past shut): largest difference from the expected weights %.3g", worst)
                if jaw < 0 || right < 0 || left < 0 || worst > 1e-4 {
                    complain("SELF-CHECK FAILED: the live layer's lids with a gain are not as expected (%.3g)", worst)
                    failures += 1
                }
            }
            // Brows. The tracker gives one value for both inner brows; an avatar with a shape for each side must get it on
            // the side whose outer brow is up, and on both when the outer brows are level. Gains multiply what is left
            // after the rest is taken off. Mirrored: the person's left is the avatar's right.
            do {
                let browShapes = ["browInnerUp", "browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight", "browDownLeft", "jawOpen"]
                c = FaceLayers.face(shapeNames: browShapes)
                let given = ["browInnerUp", "browOuterUp_L", "browOuterUp_R", "browDown_R", "jawOpen"]
                let gains: [Float] = [2.0, 1.5, 1.5, 1.25]
                let rests: [Float] = [0.2, 0.0, 0.0, 0.2, 0.0]
                c.setLiveGains(live, names: Array(given[0..<4]), gains: gains, mirror: true)
                c.setLiveRest(live, names: given, values: rests, mirror: true)
                // fed: inner, the person's left outer, right outer, right down, jaw; expected: merged, inner left, inner right, outer left, outer right, down left, jaw
                let cases: [[Float]] = [
                    [0.6, 0.0, 0.0, 0.2, 0.3,   0, 1.0, 1.0, 0, 0, 0, 0.3],                             // both inner brows, outer level
                    [0.6, 0.85, 0.05, 0.2, 0.0, 0, 0.2, 1.0, 0.075, 1.275, 0, 0],                       // the person's left brow: the avatar's right
                    [0.6, 0.05, 0.85, 0.6, 0.0, 0, 1.0, 0.2, 1.275, 0.075, 0.625, 0],                   // the person's right brow, and that side's brow down
                    [0.2, 0.4, 0.4, 0.2, 1.0,   0, 0, 0, 0.6, 0.6, 0, 1.0],                             // inner at rest
                ]
                var browRow = [Float](repeating: 0, count: 7)
                var now = 0.0, worst = 0.0
                for one in cases {
                    for _ in 0..<90 {
                        now += 1 / 60.0
                        c.setLive(live, names: given, values: Array(one[0..<5]), mirror: true)
                        c.evaluate(now: now, into: &browRow)
                    }
                    for k in 0..<7 { worst = max(worst, Double(abs(browRow[k] - one[5 + k]))) }
                }
                // An avatar with one shape for both inner brows gets the value there, with its gain; and without gains nothing changes.
                let plainShapes = ["browInnerUp", "browOuterUpLeft"]
                c = FaceLayers.face(shapeNames: plainShapes)
                c.setLiveGains(live, names: Array(given[0..<4]), gains: gains, mirror: true)
                let fed: [Float] = [0.5, 0.0, 0.8, 0.0, 0.0]
                for _ in 0..<90 {
                    now += 1 / 60.0
                    c.setLive(live, names: given, values: fed, mirror: true)
                    c.evaluate(now: now, into: &browRow)
                }
                worst = max(worst, Double(abs(browRow[0] - 1.0)), Double(abs(browRow[1] - 1.2)))
                c.setLiveGains(live, names: [], gains: [], mirror: true)
                for _ in 0..<90 {
                    now += 1 / 60.0
                    c.setLive(live, names: given, values: fed, mirror: true)
                    c.evaluate(now: now, into: &browRow)
                }
                worst = max(worst, Double(abs(browRow[0] - 0.5)), Double(abs(browRow[1] - 0.8)))
                say("live layer's brows (one inner value shared between the sides, gains): largest difference from the expected weights %.3g", worst)
                if worst > 1e-4 {
                    complain("SELF-CHECK FAILED: the live layer's brows are not as expected (%.3g)", worst)
                    failures += 1
                }
            }
            // The brows from a picture of the face. A tracker that gives both outer brows the same value whichever brow
            // is up (ARKit did), or misses a raise, is put right by how high each brow stands in the picture.
            do {
                let browShapes = ["browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight"]
                c = FaceLayers.face(shapeNames: browShapes)
                let given = ["browInnerUp", "browOuterUp_L", "browOuterUp_R"]
                let gains: [Float] = [2.0, 1.5, 1.5]
                c.setLiveGains(live, names: given, gains: gains, mirror: true)
                // fed: inner, the person's left outer, right outer; the picture: rise of the person's left brow (outer half, inner
                // half) and of the right, seen; expected: inner left, inner right, outer left, outer right (the avatar's, mirrored)
                let cases: [[Float]] = [
                    [0.6, 0.6, 0.6,   0.065, 0.0875, 0.015, 0.015, 1,   0, 1.2, 0, 0.9],                // the tracker says both, the picture the person's left
                    [0.0, 0.0, 0.0,   0.0, 0.0, 0.065, 0.0875, 1,       1.0, 0, 0.75, 0],               // the tracker saw nothing, the picture the person's right half up
                    [0.8, 0.7, 0.7,   0.10, 0.12, 0.09, 0.11, 1,        1.6, 1.6, 1.125, 1.275],        // both up; the picture sees the outer halves higher than the tracker
                    [0.5, 0.4, 0.4,   0.01, -0.02, 0.0, 0.01, 1,        1.0, 1.0, 0.6, 0.6],            // the picture sees no rise: as the tracker says
                    [0.6, 0.6, 0.6,   0.075, 0.075, 0.039, 0.039, 1,    0.6, 1.2, 0.45, 0.9],           // the right up 0.4 as far as the left: half a share
                    [0.0, 0.0, 0.0,   0.0, 0.0, 0.115, 0.01, 1,         0, 0, 1.5, 0],                  // an arched brow: its outer half up, its inner half not
                    [0.6, 0.85, 0.05, 0.14, 0.14, 0.14, 0.14, 0,        0.24, 1.2, 0.075, 1.275],       // no picture: the outer brows decide, as before
                ]
                var browRow = [Float](repeating: 0, count: 4)
                var now = 0.0, worst = 0.0
                for one in cases {
                    c.setLiveBrows(live, rise: Array(one[3..<7]), seen: Int(one[7]) != 0, mirror: true)
                    for _ in 0..<90 {
                        now += 1 / 60.0
                        c.setLive(live, names: given, values: Array(one[0..<3]), mirror: true)
                        c.evaluate(now: now, into: &browRow)
                    }
                    for k in 0..<4 { worst = max(worst, Double(abs(browRow[k] - one[8 + k]))) }
                }
                // How high the brows stand: a made-up face whose left brow is 0.35 (outer half) and 0.45 (inner half) of the eyes'
                // distance above the eyes and whose right brow 0.25 and 0.35, turned, tilted, scaled, moved and flipped (a picture's
                // y points down): the heights must not change.
                var face = [Float](repeating: 0.0, count: 478 * 3)
                func put(_ i: Int, _ x: Float, _ y: Float, _ z: Float) {
                    face[3 * i] = x
                    face[3 * i + 1] = y
                    face[3 * i + 2] = z
                }
                put(33, -45, 0, 0); put(133, -15, 0, 0); put(362, 15, 0, 0); put(263, 45, 0, 0)
                put(168, 0, 5, 3); put(2, 0, -40, 3)
                let halves = [[300, 293, 276, 283], [296, 336, 295, 285], [70, 63, 46, 53], [66, 107, 65, 55]]
                let truth: [Float] = [0.35, 0.45, 0.25, 0.35]
                for h in 0..<4 {
                    for k in 0..<4 {
                        let d = Float(k) - 1.5
                        put(halves[h][k], (h < 2 ? 30.0 : -30.0) + 3 * d, 60 * truth[h] + 0.5 * d, d)
                    }
                }
                var heights: [Float] = [0, 0, 0, 0]
                var bad = 0
                if let found = browHeights(landmarksXYZ: face) { heights = found } else { bad += 1 }
                var off = 0.0
                for h in 0..<4 { off = max(off, Double(abs(heights[h] - truth[h]))) }
                let yaw = 0.44, pitch = -0.26, roll = 0.17
                for i in 0..<478 {
                    let x = Double(face[3 * i]), y = Double(face[3 * i + 1]), z = Double(face[3 * i + 2])
                    let x1 = cos(yaw) * x + sin(yaw) * z, z1 = -sin(yaw) * x + cos(yaw) * z
                    let y2 = cos(pitch) * y - sin(pitch) * z1, z2 = sin(pitch) * y + cos(pitch) * z1
                    let x3 = cos(roll) * x1 - sin(roll) * y2, y3 = sin(roll) * x1 + cos(roll) * y2
                    put(i, Float(3.7 * x3 + 210), Float(-3.7 * y3 + 480), Float(3.7 * z2 - 60))
                }
                if let found = browHeights(landmarksXYZ: face) { heights = found } else { bad += 1 }
                for h in 0..<4 { off = max(off, Double(abs(heights[h] - truth[h]))) }
                // Where a brow rests, from what it did: at 0.30 three fifths of the time, raised to 0.42 a quarter of it, pulled down
                // to 0.25 for the rest. Raises held early on must not be taken for the rest either.
                var seenHeights: [Float] = []
                for _ in 0..<12 { seenHeights.append(0.42) }
                for _ in 0..<30 { seenHeights.append(0.30) }
                for _ in 0..<8 { seenHeights.append(0.25) }
                off = max(off, Double(abs(restingValue(seenHeights) - 0.30)), Double(abs(restingValue([]))))
                // Lips that part further than the tracker means: mouthClose is added per unit of the shapes named, after their
                // rest and gain; mirrored names; forgotten again with count 0.
                var sealOff = 0.0
                do {
                    let shapes = ["mouthClose", "mouthFunnel", "noseSneerLeft", "noseSneerRight", "jawOpen"]
                    c = FaceLayers.face(shapeNames: shapes)
                    let fedNames = ["mouthClose", "mouthFunnel", "noseSneer_L", "noseSneer_R", "jawOpen"]
                    let sealed = ["mouthFunnel", "noseSneer_L"]
                    let perUnit: [Float] = [0.1, 0.2], rests: [Float] = [0, 0.2, 0, 0, 0], fed: [Float] = [0.05, 0.6, 0.5, 0.9, 0.3]
                    c.setLiveSeal(live, names: sealed, closePerUnit: perUnit, most: 1.0, mirror: true)
                    c.setLiveRest(live, names: fedNames, values: rests, mirror: true)
                    var row = [Float](repeating: 0, count: 5)
                    for _ in 0..<90 {
                        now += 1 / 60.0
                        c.setLive(live, names: fedNames, values: fed, mirror: true)
                        c.evaluate(now: now, into: &row)
                    }
                    // funnel (0.6 - 0.2) / 0.8 = 0.5; the person's left sneer is the avatar's right: 0.5; mouthClose 0.05 + 0.1 * 0.5 + 0.2 * 0.5
                    let expected: [Float] = [0.2, 0.5, 0.9, 0.5, 0.3]
                    for k in 0..<5 { sealOff = max(sealOff, Double(abs(row[k] - expected[k]))) }
                    // No more than the most allowed: 0.15 would be added, 0.04 is.
                    c.setLiveSeal(live, names: sealed, closePerUnit: perUnit, most: 0.04, mirror: true)
                    for _ in 0..<90 {
                        now += 1 / 60.0
                        c.setLive(live, names: fedNames, values: fed, mirror: true)
                        c.evaluate(now: now, into: &row)
                    }
                    sealOff = max(sealOff, Double(abs(row[0] - 0.09)))
                    c.setLiveSeal(live, names: [], closePerUnit: [], most: 0.04, mirror: true)
                    for _ in 0..<90 {
                        now += 1 / 60.0
                        c.setLive(live, names: fedNames, values: fed, mirror: true)
                        c.evaluate(now: now, into: &row)
                    }
                    sealOff = max(sealOff, Double(abs(row[0] - 0.05)))
                }
                say("live layer's lips shut where the avatar parts them further than the tracker means: largest difference from the expected weights %.3g", sealOff)
                if sealOff > 1e-4 {
                    complain("SELF-CHECK FAILED: the live layer's lip seal is not as expected (%.3g)", sealOff)
                    failures += 1
                }
                say("live layer's brows from a picture: largest difference from the expected weights %.3g, from the brows' heights on a turned face %.3g", worst, off)
                if worst > 1e-4 || off > 1e-4 || bad != 0 {
                    complain("SELF-CHECK FAILED: the brows from a picture are not as expected (%.3g, %.3g)", worst, off)
                    failures += 1
                }
            }
            out["live_times"] = PackArray.floats([liveTimes.count], liveTimes)
            out["live_activity"] = PackArray.floats([liveTimes.count], liveActivity)
            out["live_weights"] = PackArray.floats([liveTimes.count, names.count], liveWeights)
        }
        out["control_times"] = PackArray.floats([times.count], times)
        out["control_clip_times"] = PackArray.floats([times.count], clipTimes)
        out["control_weights"] = PackArray.floats([times.count, names.count], weights)
    }
    // The same clip as a stream: pushed in pieces of uneven sizes (from one sample to a quarter of a
    // second), then whole in one piece, then in tenths of a second. All must give the frames the take has. While the pieces come
    // in, every frame must exist by the time the sound has arrived up to its own moment plus the
    // look-ahead the stream states.
    do {
        let names = plainLines(argv[3])
        let wav: (samples: [Float], sampleRate: Double)
        do {
            wav = try readWav(argv[2])
        } catch {
            complain("error: " + message(error))
            return 1
        }
        let samples = wav.samples, count = wav.samples.count, rate = wav.sampleRate
        let sizes = [1, 37, 160, 1024, 4000, 311, 2, 799, 3200, 53]
        var streamed: [Float] = []
        let ways = ["in uneven pieces", "in one piece", "in tenths of a second"]
        for way in 0..<3 {
            let whole = way == 1
            let stream: SpeechFrameStream
            do {
                stream = try SpeechFrameStream(model: model, sampleRate: rate, avatarNames: names, options: options)
            } catch {
                complain("error: " + message(error))
                return 1
            }
            if given(5) { _ = try? stream.addClosuresJSON(path: argv[5]) }
            let lookahead = stream.lookahead, fps = stream.fps
            var worstWait = 0.0, worstPush = 0.0
            var late = 0, pieces = 0
            var refused = false
            samples.withUnsafeBufferPointer { all in
                var at = 0, k = 0
                while at < count {
                    let n = whole ? count : min(way == 2 ? Int(rate / 10) : sizes[k % 10], count - at)
                    let began = DispatchTime.now().uptimeNanoseconds
                    let made = stream.push(UnsafeBufferPointer(rebasing: all[at..<(at + n)]))
                    worstPush = max(worstPush, seconds(since: began))
                    at += n
                    if made < 0 {
                        refused = true
                        return
                    }
                    // The first frame that does not exist yet: the sound must not have arrived past its moment + look-ahead.
                    let arrived = Double(at) / rate, waitingFor = Double(made) / fps + lookahead
                    if arrived > waitingFor + 1e-9 { late += 1 }
                    worstWait = max(worstWait, arrived - Double(made) / fps)
                    k += 1
                    pieces += 1
                }
            }
            if refused {
                complain("error: the stream refused a piece")
                return 1
            }
            let total: Int
            do {
                total = try stream.finish()
            } catch {
                complain("error: " + message(error))
                return 1
            }
            let got = stream.read(first: 0, count: total)
            var worst = 0.0
            let compared = min(total, take.frameCount)
            for i in 0..<(compared * names.count) { worst = max(worst, Double(abs(got[i] - take.avatarFrames[i]))) }
            var line = String(format: "stream %@: %ld frames (take: %ld), largest difference from the take %.3g; look-ahead %.4f s",
                              ways[way], total, take.frameCount, worst, lookahead)
            if !whole {
                line += String(format: "; %ld pieces, %ld of them left a frame waiting longer than the look-ahead (longest wait %.4f s), slowest piece %.2f ms",
                               pieces, late, worstWait, worstPush * 1000)
            }
            print(line)
            if total != take.frameCount || worst > 0 || late > 0 {
                complain("SELF-CHECK FAILED: the stream %@ does not give the take (frames %ld vs %ld, difference %.3g, late pieces %ld)",
                         ways[way], total, take.frameCount, worst, late)
                failures += 1
            }
            if way == 0 { streamed = got }
        }
        out["stream_frames"] = PackArray.floats([names.isEmpty ? 0 : streamed.count / names.count, names.count], streamed)

        // The controller with frames appended a few at a time gives what it gives with the whole clip set at once.
        let wholeClip = FaceLayers.face(shapeNames: names)
        let grown = FaceLayers.face(shapeNames: names)
        wholeClip.setClip(speech, frames: take.avatarFrames, frameCount: take.frameCount, fps: options.fps)
        var at = 0
        while at < take.frameCount {
            let some = min(7, take.frameCount - at)
            grown.appendClip(speech, frames: Array(take.avatarFrames[(at * names.count)..<((at + some) * names.count)]), frameCount: some, fps: options.fps)
            at += 7
        }
        var one = [Float](repeating: 0, count: names.count), other = [Float](repeating: 0, count: names.count)
        var worst = 0.0
        var i = 0
        while Double(i) / 60.0 < Double(take.frameCount) / options.fps + 0.5 {
            let now = (Double(i) + 0.25) / 60.0
            wholeClip.setClipTime(speech, seconds: now)
            grown.setClipTime(speech, seconds: now)
            wholeClip.evaluate(now: now, into: &one)
            grown.evaluate(now: now, into: &other)
            for k in 0..<names.count { worst = max(worst, Double(abs(one[k] - other[k]))) }
            i += 1
        }
        say("controller with appended frames: largest difference from the whole clip %.3g", worst)
        if worst > 0 {
            complain("SELF-CHECK FAILED: a controller given frames a few at a time differs from one given the whole clip (%.3g)", worst)
            failures += 1
        }
        out["wav_samples"] = PackArray.floats([count], samples)
        out["wav_rate"] = PackArray.floats([1], [Float(rate)])
    }
    do {
        try writePack(argv[4], out)
    } catch {
        complain("error: " + message(error))
        return 1
    }
    say("%ld frames (%.2f s of audio, %ld mel frames), %ld values -> %ld avatar shapes, jaw gain %.4f, %ld closures; mel %.0f ms, model %.0f ms",
        take.frameCount, Double(take.sampleCount) / 16000.0, take.melFrames, take.modelWidth, take.avatarWidth, take.jawGain,
        take.closureCount, take.secondsMel * 1000, take.secondsModel * 1000)
    return failures != 0 ? 3 : 0
}

exit(run())
