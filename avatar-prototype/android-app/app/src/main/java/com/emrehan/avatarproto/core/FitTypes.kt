// What goes into a fit and what comes out: the Kotlin twins of avc_view, avc_options and avc_result
// (core/include/avatar_core.h, where every field is described).
package com.emrehan.avatarproto.core

/** One photograph of the person, upright. */
class FitView(
    val width: Int, val height: Int,                              // photo size, pixels
    val fx: Double, val fy: Double, val cx: Double, val cy: Double, // photo intrinsics, pixels
    val landmarks: FloatArray,                                    // LANDMARK_COUNT x 2: x, y in photo pixels
) {
    // Optional: surface normals predicted for the photo, in camera axes. The map may cover only a rectangle:
    //   map pixel = (photo pixel - normalOrigin) * normalScale
    var normals: FloatArray? = null         // nh x nw x 3
    var normalMask: FloatArray? = null      // nh x nw, 0..1
    var nw = 0
    var nh = 0
    var normalOriginX = 0.0
    var normalOriginY = 0.0
    var normalScale = 1.0

    // Optional: measured depth, metres along the optical axis; 0 or NaN where the sensor saw nothing.
    var depth: FloatArray? = null           // dh x dw
    var dw = 0
    var dh = 0
    var dfx = 0.0
    var dfy = 0.0
    var dcx = 0.0
    var dcy = 0.0
}

class FitOptions(
    var iterations: Int = 8,            // Gauss-Newton rounds
    var priorWeight: Double = 10.0,     // pull towards the average face
    var normalWeight: Double = 2.0,     // surface-normal term, used when views carry normals
    var depthWeight: Double = 1.0,      // measured-depth term, used when views carry depth
    var refineSurface: Boolean = true,  // after the fit, move the skin towards the measured depth
    var smoothness: Double = 8.0,       // smoothness of that step
)

class FitResult(
    val vertexCount: Int,
    val points: FloatArray,         // vertexCount x 3: the person's neutral face, metres, template axes
    val pointsBasis: FloatArray,    // the same before the free surface step (identity basis only)
    val coefficients: DoubleArray,  // identity coefficients
    val rotations: DoubleArray,     // viewCount x 9, row-major: x_camera = R * X + t
    val translations: DoubleArray,  // viewCount x 3
    val secondsFit: Double,
    val secondsRefine: Double,
)
