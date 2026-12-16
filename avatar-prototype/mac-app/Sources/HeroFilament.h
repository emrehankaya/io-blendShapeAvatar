// Objective-C face of the hero's live renderer (../cartoon_lab/hero_renderer.h), with the calls of AvatarFilament that the
// Mac app's view uses. A trial on the Mac only.
#import <Foundation/Foundation.h>
#import <QuartzCore/CAMetalLayer.h>

NS_ASSUME_NONNULL_BEGIN

@interface HeroFilament : NSObject
- (instancetype)initWithLayer:(CAMetalLayer *)layer width:(int)width height:(int)height;
- (instancetype)init NS_UNAVAILABLE;
- (nullable NSString *)loadJob:(NSString *)jobText;
- (void)setWeights:(const float *)weights count:(int)count;
- (void)setYaw:(float)degrees;
- (void)setHeadYaw:(float)yaw pitch:(float)pitch roll:(float)roll;
- (void)lightingInto:(float *)values;
- (void)setLighting:(const float *)values;
- (int)lipOpeningInto:(float *)out shapes:(int)shapes;
- (int)upperTeethInto:(float *)out shapes:(int)shapes rest:(float *)restMM;
- (void)resizeToWidth:(int)width height:(int)height;
- (BOOL)draw;
- (void)latenessInto:(double *)out;
@end

NS_ASSUME_NONNULL_END
