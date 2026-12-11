/// The iPhone app reads each brow's height from the camera's picture (LiveBrows.swift there), because ARKit does not
/// tell the two brows apart. MediaPipe's brow values are not even on both sides either, so the Mac measures the heights
/// too, from the points its helper sends (LiveCamera.brows); the type is here for the shared FaceController.
enum LiveBrows {
    typealias Heights = [Float]
}
