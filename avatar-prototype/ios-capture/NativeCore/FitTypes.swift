// What goes into a fit and what comes out: the Swift twins of avc_view, avc_options and avc_result
// (core/include/avatar_core.h, where every field is described).
import Foundation

/// One photograph of the person, upright.
public struct FitView {
    public var width = 0, height = 0                     // photo size, pixels
    public var fx = 0.0, fy = 0.0, cx = 0.0, cy = 0.0    // photo intrinsics, pixels
    public var landmarks: [Float] = []                   // landmarkCount x 2: x, y in photo pixels

    // Optional: surface normals predicted for the photo, in camera axes. The map may cover only a rectangle:
    //   map pixel = (photo pixel - normalOrigin) * normalScale
    public var normals: [Float]? = nil                   // nh x nw x 3
    public var normalMask: [Float]? = nil                // nh x nw, 0..1
    public var nw = 0, nh = 0
    public var normalOriginX = 0.0, normalOriginY = 0.0, normalScale = 1.0

    // Optional: measured depth, metres along the optical axis; 0 or NaN where the sensor saw nothing.
    public var depth: [Float]? = nil                     // dh x dw
    public var dw = 0, dh = 0
    public var dfx = 0.0, dfy = 0.0, dcx = 0.0, dcy = 0.0

    public init() {}
}

public struct FitOptions {
    public var iterations = 8          // Gauss-Newton rounds
    public var priorWeight = 10.0      // pull towards the average face
    public var normalWeight = 2.0      // surface-normal term, used when views carry normals
    public var depthWeight = 1.0       // measured-depth term, used when views carry depth
    public var refineSurface = true    // after the fit, move the skin towards the measured depth
    public var smoothness = 8.0        // smoothness of that step

    public init() {}
}

public struct FitResult {
    public var vertexCount = 0
    public var points: [Float] = []        // vertexCount x 3: the person's neutral face, metres, template axes
    public var pointsBasis: [Float] = []   // the same before the free surface step (identity basis only)
    public var coefficients: [Double] = [] // identity coefficients
    public var rotations: [Double] = []    // viewCount x 9, row-major: x_camera = R * X + t
    public var translations: [Double] = [] // viewCount x 3
    public var secondsFit = 0.0, secondsRefine = 0.0

    public init() {}
}
