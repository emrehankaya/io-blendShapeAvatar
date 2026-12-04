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
- (void)resizeToWidth:(int)width height:(int)height;
/// One frame to the screen. NO when the frame was skipped.
- (BOOL)draw;
/// One frame that is never skipped; returns when the GPU has finished it. For timing.
- (void)drawAndWait;
/// One off-screen frame as RGBA8 (top row first), or nil.
- (nullable NSData *)drawAndReadRGBA;

@end

NS_ASSUME_NONNULL_END
