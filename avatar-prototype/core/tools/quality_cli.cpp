// Measures photos of a face as the phone apps do when they choose the best of several, on the Mac.
//
//   quality_cli <photos.pack> [out.pack]
//
// photos.pack: count int32 [1]; for each photo p{i}_image uint8 [h,w,1|3|4] (upright, red green blue
// first) and p{i}_landmarks float32 [478,2] (pixels). Prints a line per photo and which one would be
// kept; out.pack gets sharpness, eyes_open, mouth_open, score (float32 [count]) and best (float32 [1]).
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "avatar_core_quality.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: quality_cli <photos.pack> [out.pack]\n");
        return 2;
    }
    try {
        avc::Pack in = avc::read_pack(argv[1]);
        int count = in.at("count").i32()[0];
        std::vector<avc_photo_quality> all(count);
        std::vector<float> sharpness(count), eyes(count), mouth(count), score(count);
        for (int i = 0; i < count; ++i) {
            const avc::Array& image = in.at("p" + std::to_string(i) + "_image");
            const avc::Array& landmarks = in.at("p" + std::to_string(i) + "_landmarks");
            if (image.shape.size() != 3 || landmarks.count() != 478 * 2) throw std::runtime_error("photo " + std::to_string(i) + ": the image or its landmarks have the wrong shape");
            char error[256] = "";
            if (avc_measure_photo(image.u8(), int(image.shape[1]), int(image.shape[0]), int(image.shape[2]), landmarks.f32(), &all[i], error, sizeof(error)) != 0)
                throw std::runtime_error(error);
            sharpness[i] = all[i].sharpness; eyes[i] = all[i].eyes_open; mouth[i] = all[i].mouth_open; score[i] = all[i].score;
            std::printf("photo %d: sharpness %.3f, eyes %.3f, mouth %.3f, score %.3f (face %d px wide)\n", i, all[i].sharpness, all[i].eyes_open,
                        all[i].mouth_open, all[i].score, all[i].face_width);
        }
        float best = float(avc_best_photo(all.data(), count));
        std::printf("best: photo %d\n", int(best));
        if (argc > 2) {
            avc::Pack out;
            out["sharpness"] = avc::make_f32({uint32_t(count)}, sharpness.data());
            out["eyes_open"] = avc::make_f32({uint32_t(count)}, eyes.data());
            out["mouth_open"] = avc::make_f32({uint32_t(count)}, mouth.data());
            out["score"] = avc::make_f32({uint32_t(count)}, score.data());
            out["best"] = avc::make_f32({1}, &best);
            avc::write_pack(argv[2], out);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
