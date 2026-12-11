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

- (void)setYaw:(float)degrees {
    _renderer->setYaw(degrees);
}

- (void)setHeadYaw:(float)yaw pitch:(float)pitch roll:(float)roll {
    _renderer->setHeadPose(yaw, pitch, roll);
}

- (void)lipGap:(float *)gapMM dose:(float *)dose {
    _renderer->lipSeal(*gapMM, *dose);
}

- (int)anchorsInto:(float *)out shapes:(int)shapes {
    return (int)_renderer->anchors(out, (size_t)shapes);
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
