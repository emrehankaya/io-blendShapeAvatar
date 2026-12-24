// Objective-C face of the shared Filament avatar renderer (../filament_renderer/avatar_renderer.h),
// so Swift can use it. All calls must come from the thread that created the object.
#import <Foundation/Foundation.h>
#import <QuartzCore/CAMetalLayer.h>

NS_ASSUME_NONNULL_BEGIN

@interface AvatarFilament : NSObject

/// Draws off screen at the given size; read pictures back with -drawAndReadRGBA.
- (instancetype)initOffscreenWithWidth:(int)width height:(int)height;
/// Draws into a Metal layer on screen.
- (instancetype)initWithLayer:(CAMetalLayer *)layer width:(int)width height:(int)height;
- (instancetype)init NS_UNAVAILABLE;

/// Builds the scene from a render job (see avatar_renderer.h). Returns nil on success, otherwise what went wrong.
- (nullable NSString *)loadJob:(NSString *)jobText;
- (void)setWeights:(const float *)weights count:(int)count;
- (void)setYaw:(float)degrees;
/// The camera led round him by hand (avatar::Renderer::setOrbit).
- (void)setOrbitPitch:(float)pitch towardsFace:(float)face orbits:(BOOL)orbits;
/// The head turned on the neck, degrees (avatar::Renderer::setHeadPose): yaw to the avatar's left, pitch down, roll to its right shoulder.
- (void)setHeadYaw:(float)yaw pitch:(float)pitch roll:(float)roll;
/// The body's controls (avatar::bodyControlNames) in the folder that holds its files, in the order of -setBodyWeights:count:.
+ (NSArray<NSString *> *)bodyControlNamesIn:(NSString *)folder;
/// The gestures he can make (avatar::bodyGestureNames), in the order of -moveBody…'s gesture.
+ (NSArray<NSString *> *)bodyGestureNamesIn:(NSString *)folder;
/// Whether the job drawn has a body (`body <folder>`).
- (BOOL)hasBody;
/// The body's joints, as -setWeights:count: is for the face: a weight for each control, -1 to 1, 0 at rest.
- (void)setBodyWeights:(const float *)weights count:(int)count;
/// The body living, walking about, jumping, talking with its hands (avatar::BodyMotion, Renderer::moveBody), `seconds` on from the last call, with the
/// weights set by hand added; in place of -setBodyWeights:count:. head: 3 numbers, what to turn the head by on top of its own.
- (void)moveBodyWalking:(BOOL)walks speed:(float)speed step:(float)step jumps:(int)jumps jumpHeight:(float)height home:(int)home
             steerRight:(float)right ahead:(float)ahead alive:(BOOL)alive talk:(float)talk gesture:(int)gesture gestures:(int)gestures
                weights:(const float *)weights count:(int)count seconds:(float)seconds head:(float *)head;
/// Where he stands (3 numbers, Renderer::bodyPlace), to go on from there on another renderer.
- (void)bodyPlaceInto:(float *)place;
- (void)setBodyPlace:(const float *)place;
/// The camera's distance without loading the avatar again (avatar::Renderer::setDistance).
- (void)setDistance:(float)metres shotTimes:(float)times;
/// The scene's light (avatar::Lighting), 9 numbers: the key light's azimuth and elevation (degrees; azimuth 0 in front,
/// +90 at the picture's right), lux, colour (3, sRGB), shadows (0/1), shadow softness, and the room's light (which
/// also sets the backdrop's brightness).
- (void)lightingInto:(float *)values;
- (void)setLighting:(const float *)values;
/// The opening between the avatar's inner lips at rest, in mm, and the dose of mouthClose the renderer adds to every pose to shut it.
- (void)lipGap:(float *)gapMM dose:(float *)dose;
/// mm each blendshape parts the inner lips per unit (avatar::Renderer::lipOpening); returns how many were written.
- (int)lipOpeningInto:(float *)out shapes:(int)shapes;
/// mm of the upper incisors each blendshape uncovers per unit, and how much the resting lip leaves bare (avatar::Renderer::upperTeeth).
- (int)upperTeethInto:(float *)out shapes:(int)shapes rest:(float *)restMM;
/// Which share of the picture's width was drawn last (avatar::Renderer::resolution).
- (float)resolution;
/// Where each blendshape acts in the picture as it is drawn now: 3 numbers per shape (x and y as fractions of the
/// picture's width and height from its top left corner; 1 when the point faces the camera, else 0). Returns the shapes written.
- (int)anchorsInto:(float *)out shapes:(int)shapes;
/// The avatar's mesh over or instead of its picture (avatar::Renderer::MeshView: 0 off, 1 over, 2 edges, 3 points). NO where
/// the mesh's material is not among the resources (it is the Mac app's only).
- (BOOL)setMeshView:(int)view;
/// What the mesh is made of (avatar::Renderer::MeshPart): name, vertices, points, triangles, moved, color (3, sRGB).
- (NSArray<NSDictionary<NSString *, id> *> *)meshParts;
- (void)resizeToWidth:(int)width height:(int)height;
/// One frame to the screen. NO when the frame was skipped.
- (BOOL)draw;
/// How late the latest frame known is, in seconds from the draw that asked for it (avatar::Renderer::lateness):
/// taken up by the renderer's thread, sent, finished by the GPU, shown. Negative where the system does not say.
- (void)latenessInto:(double *)out;
/// One frame that is never skipped; returns when the GPU has finished it. For timing.
- (void)drawAndWait;
/// One off-screen frame as RGBA8 (top row first), or nil.
- (nullable NSData *)drawAndReadRGBA;

@end

NS_ASSUME_NONNULL_END
