#import "HeroFilament.h"

#include <memory>
#include <string>

#include "hero_renderer.h"

@implementation HeroFilament { std::unique_ptr<hero::Renderer> _renderer; }

- (instancetype)initWithLayer:(CAMetalLayer *)layer width:(int)width height:(int)height {
    if ((self = [super init])) _renderer = std::make_unique<hero::Renderer>((__bridge void *)layer, width, height);
    return self;
}
- (nullable NSString *)loadJob:(NSString *)jobText {
    std::string error;
    return _renderer->load(std::string(jobText.UTF8String), error) ? nil : [NSString stringWithUTF8String:error.c_str()];
}
- (void)setWeights:(const float *)weights count:(int)count { _renderer->setWeights(weights, (size_t)count); }
- (void)setYaw:(float)degrees { _renderer->setYaw(degrees); }
- (void)setHeadYaw:(float)yaw pitch:(float)pitch roll:(float)roll { _renderer->setHeadPose(yaw, pitch, roll); }
- (void)lightingInto:(float *)v {
    const hero::Lighting l = _renderer->lighting();
    const float all[9] = {l.azimuth, l.elevation, l.lux, l.color[0], l.color[1], l.color[2], l.shadows ? 1.0f : 0.0f, l.softness, l.room};
    for (int k = 0; k < 9; k++) v[k] = all[k];
}
- (void)setLighting:(const float *)v {
    hero::Lighting l;
    l.azimuth = v[0]; l.elevation = v[1]; l.lux = v[2]; l.color[0] = v[3]; l.color[1] = v[4]; l.color[2] = v[5]; l.shadows = v[6] > 0.5f; l.softness = v[7]; l.room = v[8];
    _renderer->setLighting(l);
}
- (int)lipOpeningInto:(float *)out shapes:(int)shapes { return (int)_renderer->lipOpening(out, (size_t)shapes); }
- (int)upperTeethInto:(float *)out shapes:(int)shapes rest:(float *)restMM { return (int)_renderer->upperTeeth(out, (size_t)shapes, *restMM); }
- (void)resizeToWidth:(int)width height:(int)height { _renderer->resize(width, height); }
- (BOOL)draw { return _renderer->draw(); }
- (void)latenessInto:(double *)out { _renderer->lateness(out[0], out[1], out[2], out[3]); }

@end
