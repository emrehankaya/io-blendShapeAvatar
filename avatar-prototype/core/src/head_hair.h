// The hair of an avatar made from a video's frames (head_hair.cpp).
#pragma once

#include <memory>

#include "head_common.h"

namespace avc::head {

// Which place of the head every texel of a part shows: the triangle (the template's), and where in it.
struct TexelMap {
    const avc_template* tpl = nullptr;
    vector<int> tri;
    vector<float> w;
    template <class T> T mixed(size_t at, const vector<T>& v) const {
        const int* c = &tpl->tris[3 * size_t(tri[at])];
        const double a = w[2 * at], b = w[2 * at + 1];
        return v[size_t(c[0])] * a + v[size_t(c[1])] * b + v[size_t(c[2])] * (1 - a - b);
    }
};

struct HairSurface {                    // a measured surface in the head's axes
    vector<V3> P, N;
    vector<int> T;
    vector<float> hair, skin;           // per vertex, 0..1, from the frames' masks
    vector<char> seen;
    vector<vector<float>> depth;        // per frame, half size; empty for a frame that is not used with it
};

struct HairInput {
    const avc_maker* maker;
    const Head* head;
    const vector<Camera>* cams;         // the head's axes -> camera
    double f, cx, cy;
    int front;                          // the frame whose light the skin has
    const HairSurface *front_surface, *top_surface;     // the head upright; with it bent as well (NULL: no such frames)
    const TexelMap *face, *back;
    const vector<unsigned char>* reached;               // the frames' share of the face's texels
    std::string out_dir;
    int threads;
    bool long_hair;                     // it hangs below the jaw: front_surface is then measured from all the frames, if there are enough
    const vector<char>* bent;           // the frames of the bent head
    bool all_round = false;             // short hair, measured from all round in the same way
};
struct HairOutcome { bool made = false, cap = false; int triangles = 0; std::string lines; };

// picture: the skin's two pictures (the face's, the back of the head's), red green blue and how much of it is skin; the short hair is
// painted on them. Writes the hair's files into out_dir; `lines` belong into the avatar's job.
HairOutcome make_hair(const HairInput& in, vector<unsigned char>* picture, int* size);

} // namespace avc::head
