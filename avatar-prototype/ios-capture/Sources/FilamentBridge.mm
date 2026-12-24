#import "FilamentBridge.h"

#include <memory>
#include <string>
#include <vector>

#include "avatar_renderer.h"

@implementation AvatarFilament {
    std::unique_ptr<avatar::Renderer> _renderer;
}

- (instancetype)initOffscreenWithWidth:(int)width height:(int)height {
    if ((self = [super init])) {
        _renderer = std::make_unique<avatar::Renderer>(nullptr, width, height);
    }
    return self;
}

- (instancetype)initWithLayer:(CAMetalLayer *)layer width:(int)width height:(int)height {
    if ((self = [super init])) {
        _renderer = std::make_unique<avatar::Renderer>((__bridge void *)layer, width, height);
    }
    return self;
}

- (nullable NSString *)loadJob:(NSString *)jobText {
    avatar::Job job;
    std::string error;
    if (!job.parse(std::string(jobText.UTF8String), error) || !_renderer->load(job, error)) {
        return [NSString stringWithUTF8String:error.c_str()];
    }
    return nil;
}

- (void)setWeights:(const float *)weights count:(int)count {
    _renderer->setWeights(weights, (size_t)count);
}

- (void)setOrbitPitch:(float)pitch towardsFace:(float)face orbits:(BOOL)orbits {
    _renderer->setOrbit(pitch, face, orbits);
}

- (void)setYaw:(float)degrees {
    _renderer->setYaw(degrees);
}

- (void)setHeadYaw:(float)yaw pitch:(float)pitch roll:(float)roll {
    _renderer->setHeadPose(yaw, pitch, roll);
}

+ (NSArray<NSString *> *)bodyControlNamesIn:(NSString *)folder {
    NSMutableArray *names = [NSMutableArray array];
    for (const std::string &name : avatar::bodyControlNames(folder.UTF8String)) [names addObject:@(name.c_str())];
    return names;
}

+ (NSArray<NSString *> *)bodyGestureNamesIn:(NSString *)folder {
    NSMutableArray *names = [NSMutableArray array];
    for (const std::string &name : avatar::bodyGestureNames(folder.UTF8String)) [names addObject:@(name.c_str())];
    return names;
}

- (BOOL)hasBody {
    return _renderer->hasBody();
}

- (void)setBodyWeights:(const float *)weights count:(int)count {
    _renderer->setBodyWeights(weights, (size_t)count);
}

- (void)moveBodyWalking:(BOOL)walks speed:(float)speed step:(float)step jumps:(int)jumps jumpHeight:(float)height home:(int)home
             steerRight:(float)right ahead:(float)ahead alive:(BOOL)alive talk:(float)talk gesture:(int)gesture gestures:(int)gestures
                weights:(const float *)weights count:(int)count seconds:(float)seconds head:(float *)head {
    avatar::BodyMotion motion;
    motion.walk = walks;
    motion.speed = speed;
    motion.step = step;
    motion.jumps = jumps;
    motion.jumpHeight = height;
    motion.home = home;
    motion.steer[0] = right;
    motion.steer[1] = ahead;
    motion.alive = alive;
    motion.talk = talk;
    motion.gesture = gesture;
    motion.gestures = gestures;
    _renderer->moveBody(motion, weights, (size_t)count, seconds, head);
}

- (void)bodyPlaceInto:(float *)place {
    _renderer->bodyPlace(place);
}

- (void)setBodyPlace:(const float *)place {
    _renderer->setBodyPlace(place);
}

- (void)setDistance:(float)metres shotTimes:(float)times {
    _renderer->setDistance(metres, times);
}

- (void)lightingInto:(float *)values {
    avatar::Lighting l = _renderer->lighting();
    const float all[9] = {l.azimuth, l.elevation, l.lux, l.color[0], l.color[1], l.color[2], l.shadows ? 1.0f : 0.0f, l.softness, l.room};
    for (int k = 0; k < 9; k++) values[k] = all[k];
}

- (void)setLighting:(const float *)values {
    avatar::Lighting l;
    l.azimuth = values[0]; l.elevation = values[1]; l.lux = values[2];
    l.color[0] = values[3]; l.color[1] = values[4]; l.color[2] = values[5];
    l.shadows = values[6] > 0.5f; l.softness = values[7]; l.room = values[8];
    _renderer->setLighting(l);
}

- (void)lipGap:(float *)gapMM dose:(float *)dose {
    _renderer->lipSeal(*gapMM, *dose);
}

- (int)lipOpeningInto:(float *)out shapes:(int)shapes {
    return (int)_renderer->lipOpening(out, (size_t)shapes);
}

- (float)resolution {
    return _renderer->resolution();
}

- (int)upperTeethInto:(float *)out shapes:(int)shapes rest:(float *)restMM {
    return (int)_renderer->upperTeeth(out, (size_t)shapes, *restMM);
}

- (int)anchorsInto:(float *)out shapes:(int)shapes {
    return (int)_renderer->anchors(out, (size_t)shapes);
}

- (BOOL)setMeshView:(int)view {
    return _renderer->setMeshView((avatar::Renderer::MeshView)view);
}

- (NSArray<NSDictionary<NSString *, id> *> *)meshParts {
    NSMutableArray *parts = [NSMutableArray array];
    for (const auto &p : _renderer->meshParts())
        [parts addObject:@{@"name": @(p.name.c_str()), @"vertices": @(p.vertices), @"points": @(p.points), @"triangles": @(p.triangles),
                           @"moved": @(p.moved), @"color": @[@(p.color[0]), @(p.color[1]), @(p.color[2])]}];
    return parts;
}

- (void)resizeToWidth:(int)width height:(int)height {
    _renderer->resize(width, height);
}

- (BOOL)draw {
    return _renderer->draw();
}

- (void)latenessInto:(double *)out {
    _renderer->lateness(out[0], out[1], out[2], out[3]);
}

- (void)drawAndWait {
    _renderer->drawAndWait();
}

- (nullable NSData *)drawAndReadRGBA {
    std::vector<uint8_t> pixels;
    if (!_renderer->drawAndRead(pixels)) return nil;
    return [NSData dataWithBytes:pixels.data() length:pixels.size()];
}

@end
