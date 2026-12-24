// See avatar_core_make.h. The shape's steps are those of tools/avatar_from_video.py (fit_ears, reshape, smooth_neck,
// fit_under_chin, tone_by_place), where their reasons are told; what is different here is said beside each.
#include "avatar_core_make.h"

#include <fstream>
#include <sstream>

#include "avatar_core_avatar.h"
#include "avatar_core_scan.h"
#include "avatar_core_texture.h"
#include "caught.h"
#include "head_common.h"
#include "head_hair.h"
#include "internal.h"

using namespace avc::head;

avc_maker* avc_maker_create(double focal) { auto* m = new avc_maker(); m->focal = focal; return m; }
void avc_maker_free(avc_maker* maker) { delete maker; }

// What is worn in the hair (a bow, a clip, a band) the segmenter calls clothes or something else, and left out it is a hole in the head. It is
// told from the clothes on the body by its place: a piece of those two classes that touches hair along a good part of its outline, hardly any
// skin, is small beside the hair and lies in its upper half. (A shirt is one large piece or shows low between the locks; glasses and
// earrings lie on skin.) Returns the hair with such
// pieces in it, or nothing when there are none. Looked for on a grid of some 270 cells across.
static vector<float> with_worn(const float* hair, const float* body, const float* face, const float* clothes, const float* others, int mw, int mh) {
    if (!clothes && !others) return {};
    const int step = std::max(1, mw / 270), gw = mw / step, gh = mh / step;
    const auto worn_at = [&](size_t i) { return (clothes ? clothes[i] : 0.0f) + (others ? others[i] : 0.0f); };
    enum : char { NONE, HAIR, SKIN, WORN };
    vector<char> kind(size_t(gw) * size_t(gh), NONE);
    size_t hairs = 0;
    vector<size_t> row(size_t(gh), 0);
    for (int y = 0; y < gh; ++y) for (int x = 0; x < gw; ++x) {
        const size_t i = size_t(y * step + step / 2) * size_t(mw) + size_t(x * step + step / 2);
        char& k = kind[size_t(y) * size_t(gw) + size_t(x)];
        if (hair[i] > 0.5f) { k = HAIR; ++hairs; ++row[size_t(y)]; } else if (body[i] + face[i] > 0.5f) k = SKIN; else if (worn_at(i) > 0.4f) k = WORN;
    }
    int high = 0, low = gh - 1;                         // where the hair begins and ends, but for specks
    for (size_t n = 0; high < gh - 1 && (n += row[size_t(high)]) < hairs / 100;) ++high;
    for (size_t n = 0; low > 0 && (n += row[size_t(low)]) < hairs / 100;) --low;
    vector<char> done(kind.size(), 0), take(kind.size(), 0);
    vector<int> piece;
    bool any = false;
    for (size_t first = 0; first < kind.size(); ++first) {
        if (kind[first] != WORN || done[first]) continue;
        piece.assign(1, int(first));
        done[first] = 1;
        size_t rim = 0, by_hair = 0, by_skin = 0;
        double height = 0;
        for (size_t q = 0; q < piece.size(); ++q) {
            const int x = piece[q] % gw, y = piece[q] / gw;
            height += y;
            for (auto [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
                const int u = x + dx, v = y + dy;
                if (u < 0 || v < 0 || u >= gw || v >= gh) { ++rim; continue; }
                const size_t n = size_t(v) * size_t(gw) + size_t(u);
                if (kind[n] == WORN) { if (!done[n]) { done[n] = 1; piece.push_back(int(n)); } continue; }
                ++rim; by_hair += kind[n] == HAIR; by_skin += kind[n] == SKIN;
            }
        }
        if (piece.size() < std::max<size_t>(20, hairs / 200) || 3 * piece.size() > hairs || 10 * by_hair < 3 * rim || 10 * by_skin > rim || height / double(piece.size()) > high + 0.55 * (low - high)) continue;
        any = true;
        for (int c : piece) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            const int u = c % gw + dx, v = c / gw + dy;
            if (u >= 0 && v >= 0 && u < gw && v < gh) take[size_t(v) * size_t(gw) + size_t(u)] = 1;
        }
    }
    if (!any) return {};
    vector<float> out(hair, hair + size_t(mw) * size_t(mh));
    for (int y = 0; y < mh; ++y) for (int x = 0; x < mw; ++x) {
        if (!take[size_t(std::min(y / step, gh - 1)) * size_t(gw) + size_t(std::min(x / step, gw - 1))]) continue;
        const size_t i = size_t(y) * size_t(mw) + size_t(x);
        out[i] = std::min(1.0f, out[i] + worn_at(i));
    }
    return out;
}

static int take_frame(avc_maker* m, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* landmarks,
                      const float* hair, const float* body, const float* face, const float* clothes, const float* others, int mw, int mh, float sharpness, double seconds, const float* eyes, bool link) {
    if (!m || !pixels || !hair || !body || !face || width < 64 || height < 64 || (channels != 3 && channels != 4 && channels != -4) || mw < 2 || mh < 2) return 1;
    try {
        {
            const std::lock_guard<std::mutex> one(m->adding);
            if (!m->width) { m->width = width; m->height = height; m->hw = width / 2; m->hh = height / 2; }
            if (width != m->width || height != m->height) return 1;
        }
        Frame f;
        const int hw = width / 2, hh = height / 2;
        const size_t half = size_t(hw) * size_t(hh);
        f.mask.resize(half);
        const vector<float> dressed = with_worn(hair, body, face, clothes, others, mw, mh);
        if (!dressed.empty()) hair = dressed.data();
        avc_scan_head_mask(hair, body, face, mw, mh, hw, hh, f.mask.data());
        const float* given[3] = {hair, body, face};
        for (int k = 0; k < 3; ++k) {
            f.part[k].resize(half);
            for (size_t y = 0; y < size_t(hh); ++y) for (size_t x = 0; x < size_t(hw); ++x) {
                const double u = std::min(std::max((double(x) + 0.5) * mw / double(hw) - 0.5, 0.0), mw - 1.001), v = std::min(std::max((double(y) + 0.5) * mh / double(hh) - 0.5, 0.0), mh - 1.001);
                const size_t a = size_t(v) * size_t(mw) + size_t(u);
                const double fu = u - std::floor(u), fv = v - std::floor(v);
                const float* q = given[k] + a;
                f.part[k][y * size_t(hw) + x] = (unsigned char)std::lround(255 * clamp01((q[0] * (1 - fu) + q[1] * fu) * (1 - fv) + (q[mw] * (1 - fu) + q[mw + 1] * fu) * fv));
            }
        }
        if (!landmarks) {
            // What is worn in the hair behind the head (a bow, a clip) is none of the three, and was cut out of the head: a hole with the bare
            // skull in it. In a frame without a face, what lies all round within the head belongs to the hair.
            vector<char> outside(half, 0);
            vector<size_t> edge;
            const auto reach = [&](size_t at) { if (!outside[at] && f.mask[at] < 128) { outside[at] = 1; edge.push_back(at); } };
            for (int x = 0; x < hw; ++x) { reach(size_t(x)); reach(half - 1 - size_t(x)); }
            for (int y = 0; y < hh; ++y) { reach(size_t(y) * size_t(hw)); reach(size_t(y) * size_t(hw) + size_t(hw) - 1); }
            while (!edge.empty()) {
                const size_t at = edge.back(), x = at % size_t(hw), y = at / size_t(hw);
                edge.pop_back();
                if (x > 0) reach(at - 1);
                if (x + 1 < size_t(hw)) reach(at + 1);
                if (y > 0) reach(at - size_t(hw));
                if (y + 1 < size_t(hh)) reach(at + size_t(hw));
            }
            // Only what is as large as such a thing: between curls the wall shows, and taken for hair it led the camera's search astray.
            size_t all = 0;
            for (size_t i = 0; i < half; ++i) all += f.mask[i] >= 128;
            vector<size_t> piece;
            for (size_t first = 0; first < half; ++first) {
                if (f.mask[first] >= 128 || outside[first]) continue;
                piece.assign(1, first);
                outside[first] = 1;
                for (size_t q = 0; q < piece.size(); ++q) {
                    const size_t at = piece[q], x = at % size_t(hw);
                    const auto join = [&](size_t next) { if (f.mask[next] < 128 && !outside[next]) { outside[next] = 1; piece.push_back(next); } };
                    if (x > 0) join(at - 1);
                    if (x + 1 < size_t(hw)) join(at + 1);
                    if (at >= size_t(hw)) join(at - size_t(hw));
                    if (at + size_t(hw) < half) join(at + size_t(hw));
                }
                if (50 * piece.size() > all && 4 * piece.size() < all) for (size_t at : piece) { f.mask[at] = 255; f.part[0][at] = 255; f.part[1][at] = f.part[2][at] = 0; }
            }
        }
        if (clothes || others) for (int y = 0; y < hh; ++y) for (int x = 0; x < hw; ++x) {
            unsigned char& is = f.mask[size_t(y) * size_t(hw) + size_t(x)];
            if (is >= 128) continue;
            const size_t i = size_t(std::min(int((y + 0.5) * mh / hh), mh - 1)) * size_t(mw) + size_t(std::min(int((x + 0.5) * mw / hw), mw - 1));
            if ((clothes ? clothes[i] : 0.0f) + (others ? others[i] : 0.0f) > 0.4f) is = AVC_SCAN_COVERED;
        }
        // The part of the picture round everything that may be hair or skin, with room for the windows that look for its detail.
        const int ROOM = 48;
        const unsigned char LEAST = 26;
        int left = hw, right = -1, top = hh, bottom = -1;
        for (int y = 0; y < hh; ++y) for (int x = 0; x < hw; ++x) {
            const size_t at = size_t(y) * size_t(hw) + size_t(x);
            if (f.mask[at] < 128 && std::max({f.part[0][at], f.part[1][at], f.part[2][at]}) < LEAST) continue;
            left = std::min(left, x); right = std::max(right, x); top = std::min(top, y); bottom = std::max(bottom, y);
        }
        if (right < 0) { left = top = 0; right = hw - 1; bottom = hh - 1; }
        left = std::max(left - ROOM, 0); top = std::max(top - ROOM, 0); right = std::min(right + ROOM, hw - 1); bottom = std::min(bottom + ROOM, hh - 1);
        f.x0 = 2 * left; f.y0 = 2 * top;
        f.w = (right == hw - 1 ? width : 2 * (right + 1)) - f.x0; f.h = (bottom == hh - 1 ? height : 2 * (bottom + 1)) - f.y0;
        const size_t w = size_t(f.w), step = size_t(std::abs(channels));
        f.rgb.resize(w * size_t(f.h) * 3);
        for (int y = 0; y < f.h; ++y) {
            const unsigned char* from = pixels + size_t(y + f.y0) * size_t(row_bytes) + size_t(f.x0) * step;
            unsigned char* to = &f.rgb[size_t(y) * w * 3];
            if (channels == 3) std::memcpy(to, from, w * 3);
            else for (size_t x = 0; x < w; ++x, from += 4, to += 3) { to[0] = from[channels < 0 ? 2 : 0]; to[1] = from[1]; to[2] = from[channels < 0 ? 0 : 2]; }
        }
        for (auto& p : f.part) {
            const size_t pw = size_t(f.w / 2), ph = size_t(f.h / 2);
            vector<unsigned char> held(pw * ph);
            for (size_t y = 0; y < ph; ++y) std::memcpy(&held[y * pw], &p[(y + size_t(top)) * size_t(hw) + size_t(left)], pw);
            p.swap(held);
        }
        f.small.resize(half * 3);
        for (int y = 0; y < hh; ++y) for (int x = 0; x < hw; ++x) for (size_t c = 0; c < 3; ++c) {
            const unsigned char* p = pixels + size_t(2 * y) * size_t(row_bytes) + size_t(2 * x) * step + (channels < 0 ? 2 - c : c);
            f.small[(size_t(y) * size_t(hw) + size_t(x)) * 3 + c] = (unsigned char)((p[0] + p[step] + p[row_bytes] + p[size_t(row_bytes) + step] + 2) / 4);
        }
        f.face = landmarks != nullptr;
        if (landmarks) f.marks.assign(landmarks, landmarks + 2 * AVC_LANDMARKS);
        f.seconds = seconds;
        f.gaze = eyes != nullptr;
        if (eyes) std::copy(eyes, eyes + 3, f.eyes);
        f.sharpness = sharpness;
        if (link) {
            Frame spots;
            spots.spots = find_spots(f, width, height);
            spots.link = true; spots.face = false; spots.seconds = seconds;
            f = std::move(spots);
        }
        const std::lock_guard<std::mutex> one(m->adding);
        m->frames.push_back(std::move(f));
        return 0;
    } catch (...) { return 1; }
}

int avc_maker_add(avc_maker* m, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* landmarks,
                  const float* hair, const float* body, const float* face, const float* clothes, const float* others, int mw, int mh, float sharpness, double seconds, const float* eyes) {
    return take_frame(m, pixels, width, height, channels, row_bytes, landmarks, hair, body, face, clothes, others, mw, mh, sharpness, seconds, eyes, false);
}

int avc_maker_add_link(avc_maker* m, const unsigned char* pixels, int width, int height, int channels, int row_bytes,
                       const float* hair, const float* body, const float* face, const float* clothes, const float* others, int mw, int mh, double seconds) {
    return take_frame(m, pixels, width, height, channels, row_bytes, nullptr, hair, body, face, clothes, others, mw, mh, 0, seconds, nullptr, true);
}

void avc_maker_add_look(avc_maker* m, const float* landmarks, const float* eyes) {
    if (!m || !landmarks) return;
    const double open = eyes_open(landmarks);
    const std::lock_guard<std::mutex> one(m->adding);
    m->looks.push_back({open, eyes && into_lens(eyes)});
}

int avc_maker_add_teeth(avc_maker* m, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* marks, float jaw_open) {
    if (!m || !pixels || !marks || width < 64 || height < 64 || (channels != 3 && channels != 4 && channels != -4) || jaw_open > 0.3f) return 0;
    try {
        const auto apart = [&](int a, int b) { return std::hypot(double(marks[2 * a] - marks[2 * b]), double(marks[2 * a + 1] - marks[2 * b + 1])); };
        const double pupils = apart(468, 473), a = apart(1, 33), b = apart(1, 263);
        if (!(pupils >= 40) || std::fabs(a - b) / (a + b) > 0.08) return 0;            // small or from the side
        const double top = marks[2 * 13 + 1], bottom = marks[2 * 14 + 1], x = (marks[2 * 13] + marks[2 * 14]) / 2;
        if ((bottom - top) / pupils < 0.15) return 0;
        // Down a narrow band at the middle of the mouth, from lip to lip: the dark line where the rows meet, then the lower lip's shadow.
        const int half = std::max(1, int(0.05 * pupils)), x0 = std::max(int(x) - half, 0), x1 = std::min(int(x) + half, width), y0 = std::max(int(top), 0), y1 = std::min(int(bottom) + 2, height);
        const int n = y1 - y0, step = std::abs(channels);
        if (n < 10 || x1 <= x0) return 0;
        vector<double> band(static_cast<size_t>(n));
        for (int y = 0; y < n; ++y) {
            const unsigned char* p = pixels + size_t(y + y0) * size_t(row_bytes) + size_t(x0) * size_t(step);
            for (int k = x0; k < x1; ++k, p += step) band[size_t(y)] += p[0] + p[1] + p[2];
        }
        const auto least = [&](double from, double to) { return double(std::min_element(band.begin() + int(from * n), band.begin() + int(to * n)) - band.begin()); };
        const double meet = least(0.25, 0.65), low = least(0.8, 1);
        const std::lock_guard<std::mutex> one(m->adding);
        m->bare[0].push_back(meet / pupils); m->bare[1].push_back((low - meet) / pupils);
        return 1;
    } catch (...) { return 0; }
}

avc_make_options avc_make_default_options(void) {
    avc_make_options o = {};
    o.surface_views = 48;
    o.surface_grid = 256;
    o.thorough = 1;
    o.hair = 1;
    return o;
}

namespace {

// Everything one making needs; the steps in order.
struct Making {
    avc_maker& m;
    const avc_template* tpl;
    avc_make_options opt;
    avc_make_report& rep;
    int threads;
    Head head;
    double f = 0, cx = 0, cy = 0;
    vector<Camera> cams;                // of every frame, in the measured surface's axes; then in the finished head's
    vector<char> good;                  // its camera was found and the neck is straight in it
    vector<char> top;                   // a frame of the bent head whose camera was found
    vector<char> away;                  // a frame of the head turned away, its side or its back, whose camera was found
    vector<double> yaw, up;             // where each frame looks from, degrees; up: the camera's height
    vector<V3> S, SN;                   // the measured surface's vertices and normals
    vector<int> ST;                     // its triangles (the largest piece)
    vector<float> skin, haired;         // per vertex of it, 0..1
    vector<vector<float>> depth;        // half size, per frame that is used
    vector<int> fitting, painting;      // frames
    // The depths of the frames the surface was measured from: the hair's own surface is measured from many of the same.
    std::unique_ptr<avc_scan_memory, void (*)(avc_scan_memory*)> measured{nullptr, avc_scan_memory_free};

    Making(avc_maker& maker, const avc_template* t, const avc_make_options& o, avc_make_report& r) : m(maker), tpl(t), opt(o), rep(r), head(t) {
        threads = o.threads > 0 ? o.threads : std::max(1, int(std::thread::hardware_concurrency()));
    }

    void find_cameras() {
        const int all = int(m.frames.size());
        vector<int> faces;                              // the frames whose landmarks are known
        for (int k = 0; k < all; ++k) if (m.frames[size_t(k)].face) faces.push_back(k);
        const int n = int(faces.size());
        vector<avc_scan_frame> list(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
            const Frame& fr = m.frames[size_t(faces[size_t(k)])];
            list[size_t(k)] = {fr.rgb.data(), fr.mask.data(), fr.marks.data(), m.width, m.height, fr.x0, fr.y0, fr.w, fr.h, 1};
        }
        avc_scan_cameras c = {};
        char why[256] = "";
        const auto found = [&](const avc_scan_cameras& of) { int q = 0; for (int k = 0; k < of.frame_count; ++k) q += of.placed[k] != 0; return q; };
        bool some = avc_scan_find_cameras(tpl, list.data(), n, m.focal, threads, &c, why, sizeof(why)) == 0;
        // The lens is found together with the cameras, from one guess. On one video that ended at a wrong one, with 19 of 48 frames in place,
        // where from another guess 45 were: when many are missing the others are tried.
        if (!(m.focal > 0) && (!some || found(c) < 0.8 * n)) for (double guess : {0.80, 0.88, 0.95}) {
            avc_scan_cameras other = {};
            char no[256] = "";
            if (avc_scan_find_cameras(tpl, list.data(), n, guess * std::max(m.width, m.height), threads, &other, no, sizeof(no)) != 0) continue;
            if (!some || found(other) > found(c)) { if (some) avc_scan_cameras_free(&c); c = other; some = true; }
            else avc_scan_cameras_free(&other);
        }
        if (!some) throw std::runtime_error(why);
        f = c.focal; cx = c.cx; cy = c.cy;
        rep.focal = f; rep.camera_error = c.error;
        for (int i = 0; i < head.N; ++i) head.P[size_t(i)] = {c.points[3 * i], c.points[3 * i + 1], c.points[3 * i + 2]};
        V3 centre;
        int marks = 0;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) { centre = centre + head.mark(l); ++marks; }
        centre = centre * (1.0 / std::max(marks, 1));
        cams.resize(size_t(all)); good.assign(size_t(all), 0); top.assign(size_t(all), 0); away.assign(size_t(all), 0); yaw.assign(size_t(all), 0); up.assign(size_t(all), 0);
        rep.frames = n;
        const int links = int(std::count_if(m.frames.begin(), m.frames.end(), [](const Frame& f) { return f.link; }));
        rep.top_frames = all - n - links;
        vector<char> placed(size_t(all), 0);
        auto look = [&](int k) {
            const V3 e = cams[size_t(k)].eye() - centre;
            yaw[size_t(k)] = std::atan2(e.x, -e.y) * 57.29578;
            up[size_t(k)] = std::asin(e.z / std::max(length(e), 1e-9)) * 57.29578;
        };
        for (int q = 0; q < n; ++q) {
            const int k = faces[size_t(q)];
            std::copy(c.rotations + 9 * q, c.rotations + 9 * q + 9, cams[size_t(k)].R);
            std::copy(c.translations + 3 * q, c.translations + 3 * q + 3, cams[size_t(k)].t);
            look(k);
            rep.placed += c.placed[q];
            placed[size_t(k)] = char(c.placed[q]);
            // With the chin raised far the neck bends under the head: no longer one solid thing.
            good[size_t(k)] = c.placed[q] && up[size_t(k)] > -32;
        }
        avc_scan_cameras_free(&c);
        if (rep.top_frames > 0 && opt.hair) {
            const vector<char> before = placed;
            track_frames(m, f, cx, cy, cams, placed, threads, rep.top_error);
            for (int k = 0; k < all; ++k) if (placed[size_t(k)] && !before[size_t(k)] && !m.frames[size_t(k)].link && !m.frames[size_t(k)].face) {
                ++rep.top_placed;
                look(k);
                // Seen from its side or from behind and not from high above: the head is upright there, only turned away.
                const bool aside = std::fabs(yaw[size_t(k)]) > 50 && std::fabs(up[size_t(k)]) < 45;
                (aside ? away : top)[size_t(k)] = 1;
                rep.away_placed += aside;
            }
        }
        if (opt.debug_folder) {
            FILE* o = std::fopen((std::string(opt.debug_folder) + "/cameras.txt").c_str(), "w");
            if (o) {
                std::fprintf(o, "%.6f %.6f %.6f\n", f, cx, cy);
                for (int k = 0; k < all; ++k) {
                    std::fprintf(o, "%d %d %d", k, int(m.frames[size_t(k)].face), int(placed[size_t(k)]));
                    for (int i = 0; i < 3; ++i) std::fprintf(o, " %.8f %.8f %.8f %.8f", cams[size_t(k)].R[3 * i], cams[size_t(k)].R[3 * i + 1], cams[size_t(k)].R[3 * i + 2], cams[size_t(k)].t[i]);
                    std::fprintf(o, "\n");
                }
                std::fclose(o);
            }
        }
        if (std::count(good.begin(), good.end(), 1) < 8) throw std::runtime_error("too few frames whose place round the head could be found");
    }

    // The sharpest good frame near a direction, or -1. level: the camera's height wanted.
    int seen_from(double way, double level, double reach) const {
        int best = -1;
        double most = -1;
        for (size_t k = 0; k < cams.size(); ++k) {
            const double a = yaw[k] - way, b = up[k] - level;
            if (!good[k] || std::fabs(a) > reach || std::fabs(b) > 18) continue;
            const double s = m.frames[k].sharpness * std::exp(-0.5 * a * a / 36 - 0.5 * b * b / 64);
            if (s > most) { most = s; best = int(k); }
        }
        return best;
    }

    void measure_surface() {
        // Frames spread over the directions: the most frontal first, then always the one furthest from those taken.
        vector<V3> way(cams.size());
        for (size_t k = 0; k < cams.size(); ++k) { const double a = yaw[k] / 57.29578, b = up[k] / 57.29578; way[k] = {std::sin(a) * std::cos(b), -std::cos(a) * std::cos(b), std::sin(b)}; }
        vector<int> views;
        vector<double> gap(cams.size(), 1e9);
        int at = -1;
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && (at < 0 || way[k].y < way[size_t(at)].y)) at = int(k);
        while (at >= 0 && int(views.size()) < opt.surface_views) {
            views.push_back(at);
            int far = -1;
            for (size_t k = 0; k < cams.size(); ++k) {
                if (!good[k]) continue;
                gap[k] = std::min(gap[k], length(way[k] - way[size_t(at)]));
                if (gap[k] > 0 && (far < 0 || gap[k] > gap[size_t(far)])) far = int(k);
            }
            at = far;
        }
        rep.surface_views = int(views.size());
        vector<avc_scan_view> list;
        for (int k : views) {
            const Frame& fr = m.frames[size_t(k)];
            avc_scan_view v = {};
            v.rgb = fr.small.data(); v.mask = fr.mask.data(); v.width = m.hw; v.height = m.hh;
            v.fx = v.fy = f / 2; v.cx = (cx + 0.5) / 2 - 0.5; v.cy = (cy + 0.5) / 2 - 0.5;
            std::copy(cams[size_t(k)].R, cams[size_t(k)].R + 9, v.R);
            std::copy(cams[size_t(k)].t, cams[size_t(k)].t + 3, v.t);
            v.picture = k + 1;
            list.push_back(v);
        }
        if (opt.hair && rep.top_placed >= 6) measured.reset(avc_scan_memory_create());
        avc_scan_options o = avc_scan_default_options();
        if (!opt.thorough) { o.neighbours = 4; o.iterations = 2; o.window = 4; }
        o.grid = opt.surface_grid;
        o.threads = threads;
        o.memory = measured.get();
        avc_scan_mesh mesh = {};
        char why[256] = "";
        if (avc_scan_head(list.data(), int(list.size()), &o, &mesh, nullptr, why, sizeof(why)) != 0) throw std::runtime_error(why);
        S.resize(size_t(mesh.vertex_count)); SN.resize(S.size());
        for (size_t i = 0; i < S.size(); ++i) {
            S[i] = {mesh.positions[3 * i], mesh.positions[3 * i + 1], mesh.positions[3 * i + 2]};
            SN[i] = {mesh.normals[3 * i], mesh.normals[3 * i + 1], mesh.normals[3 * i + 2]};
        }
        // Its largest piece.
        vector<int> root(S.size());
        for (size_t i = 0; i < root.size(); ++i) root[i] = int(i);
        std::function<int(int)> top = [&](int i) { while (root[size_t(i)] != i) { root[size_t(i)] = root[size_t(root[size_t(i)])]; i = root[size_t(i)]; } return i; };
        for (int k = 0; k < mesh.triangle_count; ++k) for (int j = 1; j < 3; ++j) root[size_t(top(mesh.triangles[3 * k + j]))] = top(mesh.triangles[3 * k]);
        vector<int> count(S.size(), 0);
        for (int k = 0; k < mesh.triangle_count; ++k) ++count[size_t(top(mesh.triangles[3 * k]))];
        const int largest = int(std::max_element(count.begin(), count.end()) - count.begin());
        for (int k = 0; k < mesh.triangle_count; ++k) if (top(mesh.triangles[3 * k]) == largest) ST.insert(ST.end(), mesh.triangles + 3 * k, mesh.triangles + 3 * k + 3);
        avc_scan_mesh_free(&mesh);
        rep.surface_vertices = int(S.size());
        if (ST.size() < 3000) throw std::runtime_error("the frames gave no surface of the head");

        // How far the surface is in every frame that will be looked at, and what each of its places is.
        depth.resize(cams.size());
        side_by_side(int(cams.size()), threads, [&](int a, int b) {
            for (int k = a; k < b; ++k) if (good[size_t(k)]) draw_depth(S, ST, cams[size_t(k)], f / 2, (cx + 0.5) / 2 - 0.5, (cy + 0.5) / 2 - 0.5, m.hw, m.hh, depth[size_t(k)]);
        });
        skin.assign(S.size(), 0); haired.assign(S.size(), 0);
        side_by_side(int(S.size()), threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                double sum[3] = {0, 0, 0}, weight = 0;
                for (int k : views) {
                    int x, y;
                    const double facing = sees(k, S[size_t(i)], SN[size_t(i)], x, y);
                    if (facing < 0.2) continue;
                    for (int c = 0; c < 3; ++c) sum[c] += facing * m.frames[size_t(k)].part_at(c, x, y) / 255.0;
                    weight += facing;
                }
                if (weight <= 0) continue;
                haired[size_t(i)] = float(sum[0] / weight);
                skin[size_t(i)] = float(clamp01((sum[1] + sum[2] - sum[0]) / weight));
            }
        });
        if (opt.debug_folder) leave_surface();
    }

    // How squarely frame k sees a place of the surface (0: not at all), and where, in its half-size picture.
    double sees(int k, V3 p, V3 n, int& x, int& y) const {
        const Camera& c = cams[size_t(k)];
        const V3 q = c.to(p);
        if (q.z < 0.02) return 0;
        x = int(std::lround(f / 2 * q.x / q.z + (cx + 0.5) / 2 - 0.5)); y = int(std::lround(f / 2 * q.y / q.z + (cy + 0.5) / 2 - 0.5));
        if (x < 2 || y < 2 || x >= m.hw - 2 || y >= m.hh - 2) return 0;
        const float d = depth[size_t(k)][size_t(y) * size_t(m.hw) + size_t(x)];
        if (!(d > 0) || std::fabs(d - q.z) > 0.004) return 0;
        return std::max(0.0, dot(unit(c.eye() - p), n));
    }

    void leave_surface() const {
        const std::string name = std::string(opt.debug_folder) + "/surface.obj";
        FILE* o = std::fopen(name.c_str(), "w");
        if (!o) return;
        for (size_t i = 0; i < S.size(); ++i) std::fprintf(o, "v %.5f %.5f %.5f %.3f %.3f 0\n", S[i].x, S[i].y, S[i].z, skin[i], haired[i]);
        for (size_t k = 0; k < ST.size(); k += 3) std::fprintf(o, "f %d %d %d\n", ST[k] + 1, ST[k + 1] + 1, ST[k + 2] + 1);
        std::fclose(o);
    }

    // The template's head fitted to real frames: their landmarks, and the surface as each frame's depth.
    void fit() {
        vector<double> levels;
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && std::fabs(yaw[k]) < 20 && std::fabs(up[k]) < 22) levels.push_back(up[k]);
        const double level = std::min(std::max(middle_of(levels), -5.0), 12.0);
        const auto from_about = [&](double height) {
            vector<int> out;
            for (double way : {0.0, 35.0, -35.0, 20.0, -20.0}) {
                const int k = seen_from(way, height, 15);
                if (k >= 0 && std::find(out.begin(), out.end(), k) == out.end()) out.push_back(k);
            }
            return out;
        };
        const auto sides = [&](const vector<int>& of) {       // seen from the front, and from either side
            int front = 0, left = 0, right = 0;
            for (int k : of) { const double y = yaw[size_t(k)]; front |= std::fabs(y) < 15; left |= y < -22; right |= y > 22; }
            return front + left + right;
        };
        fitting = from_about(level);
        // The turn may have been filmed from higher or lower than the other frames of the front (the chin raised, the head bent): then the
        // height from which most sides are seen. (One video was filmed from 20 to 26 degrees above, and gave no front at all.)
        for (double height : {6.0, 14.0, 22.0, 30.0, -12.0}) {
            if (sides(fitting) == 3) break;
            const vector<int> other = from_about(height);
            if (!other.empty() && std::fabs(yaw[size_t(other[0])]) <= 15 && (sides(other) > sides(fitting) || std::fabs(yaw[size_t(fitting.empty() ? other[0] : fitting[0])]) > 15)) fitting = other;
        }
        if (fitting.size() < 2 || std::fabs(yaw[size_t(fitting[0])]) > 15) throw std::runtime_error("no frame that shows the face from the front");
        rep.fit_views = int(fitting.size());
        vector<avc_view> views;
        for (int k : fitting) {
            avc_view v = {};
            v.width = m.width; v.height = m.height;
            v.fx = v.fy = f; v.cx = cx + 0.5; v.cy = cy + 0.5;
            v.landmarks = m.frames[size_t(k)].marks.data();
            v.n_scale = 1;
            v.depth = depth[size_t(k)].data(); v.dw = m.hw; v.dh = m.hh;
            v.dfx = v.dfy = f / 2; v.dcx = (cx + 0.5) / 2; v.dcy = (cy + 0.5) / 2;
            views.push_back(v);
        }
        avc_options o = avc_default_options();
        avc_result r = {};
        char why[256] = "";
        const vector<V3> before = head.P;
        if (avc_fit(tpl, views.data(), int(views.size()), &o, &r, why, sizeof(why)) != 0) throw std::runtime_error(why);
        vector<V3> from, to;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) from.push_back(head.mark(l));
        for (int i = 0; i < head.N; ++i) head.P[size_t(i)] = {r.points[3 * i], r.points[3 * i + 1], r.points[3 * i + 2]};
        avc_result_free(&r);
        for (int l = 0; l < 468; ++l) if (head.sound(l)) to.push_back(head.mark(l));
        lay_surface(similarity(from, to));
    }

    // The surface, its cameras and its depths carried onto the fitted face: by the landmarks, then by sliding (ICP).
    void lay_surface(Lay lay) {
        vector<V3> marks;
        V3 centre;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) { marks.push_back(head.mark(l)); centre = centre + marks.back(); }
        centre = centre * (1.0 / double(marks.size()));
        const Dots spots(marks, 0.012);
        vector<V3> face;
        for (int v : tpl->skin) if (spots.nearest(head.P[size_t(v)], 0.012) < 0.012) face.push_back(head.P[size_t(v)]);
        const vector<V3> own = S;
        vector<double> far(face.size());
        for (int round = 0; round < 15; ++round) {
            for (size_t i = 0; i < S.size(); ++i) S[i] = lay(own[i]);
            vector<int> near;
            for (size_t k = 0; k < ST.size(); k += 3) if (length(S[size_t(ST[k])] - centre) < 0.16) near.insert(near.end(), {ST[k], ST[k + 1], ST[k + 2]});
            Surface cloud;
            cloud.build(S, near);
            vector<Surface::Hit> hits(face.size());
            side_by_side(int(face.size()), threads, [&](int a, int b) { for (int i = a; i < b; ++i) { hits[size_t(i)] = cloud.nearest(face[size_t(i)], 0.03); far[size_t(i)] = hits[size_t(i)].far; } });
            const double limit = std::min(0.008, 2.5 * middle_of(far));
            vector<V3> a, b;
            for (size_t i = 0; i < face.size(); ++i) if (hits[i].tri >= 0 && far[i] < limit) { a.push_back(hits[i].at); b.push_back(face[i]); }
            if (a.size() < 200) throw std::runtime_error("the surface does not lie on the face");
            lay = lay.then(similarity(a, b));
        }
        avc_scan_memory_scale(measured.get(), lay.s);
        for (size_t i = 0; i < S.size(); ++i) { S[i] = lay(own[i]); SN[i] = lay.turn(SN[i]); }
        for (size_t k = 0; k < cams.size(); ++k) {          // x' = s (R x + t), with x = Q^T (X - T) / s
            Camera c = cams[k], o;
            for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { o.R[3 * i + j] = 0; for (int q = 0; q < 3; ++q) o.R[3 * i + j] += c.R[3 * i + q] * lay.R[3 * j + q]; }
            const double T[3] = {lay.t.x, lay.t.y, lay.t.z};
            for (int i = 0; i < 3; ++i) o.t[i] = lay.s * c.t[i] - (o.R[3 * i] * T[0] + o.R[3 * i + 1] * T[1] + o.R[3 * i + 2] * T[2]);
            cams[k] = o;
            for (float& d : depth[k]) d = float(d * lay.s);
        }
    }

    // Triangles of the surface near the head whose vertices pass.
    template <class F> vector<int> pieces(F&& passes) const {
        vector<int> out;
        for (size_t k = 0; k < ST.size(); k += 3) if (passes(size_t(ST[k]), size_t(ST[k + 1]), size_t(ST[k + 2]))) out.insert(out.end(), {ST[k], ST[k + 1], ST[k + 2]});
        return out;
    }

    void fit_ears() {
        const vector<char> ears = head.ears();
        Surface cloud;
        cloud.build(S, pieces([&](size_t a, size_t b, size_t c) { return skin[a] + skin[b] + skin[c] > 1.5; }));
        const vector<V3> old_normals = head.normals();
        rep.ears_mm[0] = rep.ears_mm[1] = -1;
        for (int side = 0; side < 2; ++side) {
            vector<char> region(size_t(head.N), 0);
            int cores = 0;
            for (int v : head.verts) if (ears[size_t(v)] && (head.P[size_t(v)].x > 0) == (side == 1)) { region[size_t(v)] = 1; ++cores; }
            if (cores < 50 || cloud.empty()) continue;
            const vector<char> core = region;
            auto anywhere = [](int) { return true; };
            for (int k = 0; k < 3; ++k) head.grow(region, anywhere);
            vector<char> all = region;
            head.grow(all, anywhere);
            vector<int> idx;
            for (int v : head.verts) if (all[size_t(v)]) idx.push_back(v);
            const Cloth cloth(head.N, idx, head.edges);
            const size_t n = idx.size();
            vector<V3> P(n), Q(n);
            for (size_t i = 0; i < n; ++i) P[i] = head.P[size_t(idx[i])];

            // As one piece.
            Lay lay;
            auto apart = [&](const vector<V3>& x) { vector<double> d; for (size_t i = 0; i < n; ++i) if (core[size_t(idx[i])]) d.push_back(cloud.nearest(x[i], 0.04).far); return middle_of(d); };
            const double before = apart(P);
            for (int round = 0; round < 40; ++round) {
                vector<Surface::Hit> hits(n);
                vector<double> far;
                side_by_side(int(n), threads, [&](int a, int b) { for (int i = a; i < b; ++i) { Q[size_t(i)] = lay(P[size_t(i)]); if (core[size_t(idx[size_t(i)])]) hits[size_t(i)] = cloud.nearest(Q[size_t(i)], 0.04); } });
                for (size_t i = 0; i < n; ++i) if (core[size_t(idx[i])]) far.push_back(hits[i].far);
                const double limit = std::min(0.015, std::max(0.004, 2.5 * middle_of(far)));
                vector<V3> a, b;
                for (size_t i = 0; i < n; ++i) if (core[size_t(idx[i])] && hits[i].tri >= 0 && hits[i].far < limit && dot(cloud.facing[size_t(hits[i].tri)], lay.turn(old_normals[size_t(idx[i])])) > 0.2) { a.push_back(Q[i]); b.push_back(hits[i].at); }
                if (a.size() < 50) break;
                Lay step = similarity(a, b);
                const double size = std::min(std::max(step.s * lay.s, 0.6), 1.4) / lay.s;
                if (size != step.s) {               // held: the shift goes with the size
                    V3 ma, mb;
                    for (size_t i = 0; i < a.size(); ++i) { ma = ma + a[i]; mb = mb + b[i]; }
                    step.s = size;
                    step.t = mb * (1.0 / double(a.size())) - step.turn(ma * (1.0 / double(a.size()))) * size;
                }
                lay = lay.then(step);
            }
            for (size_t i = 0; i < n; ++i) Q[i] = lay(P[i]);
            if (apart(Q) >= before) Q = P;

            // Vertex by vertex, the neighbours' moves held alike, ever less stiffly. The border stays.
            vector<double> move[3];
            for (auto& c : move) c.assign(n, 0);
            const double stages[7][2] = {{20, 0}, {10, 0}, {6, 0.008}, {3, 0.006}, {1.5, 0.005}, {1.5, 0.004}, {1.5, 0.004}};
            const vector<V3> start = head.P;
            for (auto& stage : stages) {
                for (size_t i = 0; i < n; ++i) head.P[size_t(idx[i])] = P[i] + V3{move[0][i], move[1][i], move[2][i]};
                const vector<V3> normal = head.normals();
                vector<V3> want(n);
                vector<double> weight(n, 0), hold(n);
                side_by_side(int(n), threads, [&](int a, int b) {
                    for (int i_ = a; i_ < b; ++i_) {
                        const size_t i = size_t(i_), v = size_t(idx[i]);
                        if (stage[1] == 0) { want[i] = Q[i]; weight[i] = core[v] ? 1 : 0; continue; }
                        if (!region[v]) continue;
                        const auto h = cloud.nearest(head.P[v], stage[1]);
                        if (h.tri < 0 || dot(cloud.facing[size_t(h.tri)], normal[v]) < 0.2) continue;
                        want[i] = h.at; weight[i] = 1;
                    }
                });
                for (size_t i = 0; i < n; ++i) hold[i] = weight[i] + (region[size_t(idx[i])] ? 0 : 1000) + 1e-4;
                for (int c = 0; c < 3; ++c) {
                    vector<double> b(n);
                    for (size_t i = 0; i < n; ++i) { const V3 d = want[i] - P[i]; b[i] = weight[i] * (c == 0 ? d.x : c == 1 ? d.y : d.z); }
                    cloth.solve(hold, stage[0], 0, b, move[c]);
                }
            }
            for (size_t i = 0; i < n; ++i) head.P[size_t(idx[i])] = P[i] + V3{move[0][i], move[1][i], move[2][i]};
            vector<V3> done(n);
            for (size_t i = 0; i < n; ++i) done[i] = head.P[size_t(idx[i])];
            const double after = apart(done);
            if (after > before) head.P = start; else rep.ears_mm[side] = after * 1000;
        }
    }

    // The rest of the bare skin brought to the surface along its normals. Unlike on the Mac, nothing is learnt from the
    // hair's surface (these avatars show the skull, and it came out dented), and skin within 7 mm of hair is not asked: strands
    // over it had made bumps of the forehead.
    void reshape() {
        vector<V3> hair;
        for (size_t i = 0; i < S.size(); ++i) if (haired[i] > 0.3f) hair.push_back(S[i]);
        const Dots strands(hair, 0.007);
        vector<float> bare(S.size());
        for (size_t i = 0; i < S.size(); ++i) bare[i] = skin[i] > 0.05f && strands.nearest(S[i], 0.007) >= 0.007 ? skin[i] : 0;
        Surface cloud;
        cloud.build(S, ST);
        const Cloth cloth(head.N, head.verts, head.edges);
        const size_t n = head.verts.size();
        const vector<char> ears = head.ears(), sockets = head.sockets();
        vector<char> held(n, 0);
        const std::pair<V3, double> away[] = {{(head.mark(33) + head.mark(133)) * 0.5, 0.020}, {(head.mark(362) + head.mark(263)) * 0.5, 0.020}, {(head.mark(13) + head.mark(14)) * 0.5, 0.018},
                                             {head.mark(98), 0.014}, {head.mark(327), 0.014}, {head.mark(2), 0.014}};
        for (size_t i = 0; i < n; ++i) {
            held[i] = ears[size_t(head.verts[i])] || sockets[size_t(head.verts[i])];
            for (auto& [c, r] : away) if (length(head.P[size_t(head.verts[i])] - c) < r) held[i] = 1;
        }
        vector<double> moved(n, 0);
        for (int round = 0; round < 3; ++round) {
            const vector<V3> normal = head.normals();
            vector<double> weight(n, 0), b(n, 0), shift;
            side_by_side(int(n), threads, [&](int from, int to) {
                for (int i_ = from; i_ < to; ++i_) {
                    const size_t i = size_t(i_), v = size_t(head.verts[i]);
                    if (held[i]) continue;
                    const auto h = cloud.nearest(head.P[v], 0.020);
                    if (h.tri < 0 || cloud.value(bare, h) < 0.6 || dot(cloud.facing[size_t(h.tri)], normal[v]) < 0.4) continue;
                    const V3 d = h.at - head.P[v];
                    const double along = dot(d, normal[v]);
                    if (length(d - normal[v] * along) > 0.004 + 0.5 * std::fabs(along)) continue;
                    weight[i] = 1; b[i] = along;
                }
            });
            for (size_t i = 0; i < n; ++i) weight[i] += 0.02 + (held[i] ? 1000 : 0);
            cloth.solve(weight, 2, 6, b, shift);
            for (size_t i = 0; i < n; ++i) {
                const double whole = std::min(std::max(moved[i] + shift[i], -0.025), 0.025), step = whole - moved[i];
                moved[i] = whole;
                head.P[size_t(head.verts[i])] = head.P[size_t(head.verts[i])] + normal[size_t(head.verts[i])] * step;
            }
        }
    }

    void smooth_neck() {
        const size_t N = size_t(head.N);
        vector<V3> base(N);
        for (size_t i = 0; i < N; ++i) base[i] = {tpl->P[3 * i], tpl->P[3 * i + 1], tpl->P[3 * i + 2]};
        const Lay lay = similarity(base, head.P);
        vector<V3> own(N), next(N);
        for (size_t i = 0; i < N; ++i) { base[i] = lay(base[i]); own[i] = head.P[i] - base[i]; }
        const double chin = head.mark(152).z;
        vector<int> every(N);
        for (size_t i = 0; i < N; ++i) every[i] = int(i);
        const Cloth mesh(head.N, every, head.all_edges);
        vector<double> share(N);
        for (size_t i = 0; i < N; ++i) share[i] = ramp((chin - 0.005 - head.P[i].z) / 0.025);
        for (int round = 0; round < 200; ++round) {
            for (size_t i = 0; i < N; ++i) {
                next[i] = own[i];
                if (share[i] <= 0 || mesh.degree(i) == 0) continue;
                V3 sum;
                for (int e = mesh.start[i]; e < mesh.start[i + 1]; ++e) sum = sum + own[size_t(mesh.next[size_t(e)])];
                next[i] = own[i] + (sum * (1.0 / mesh.degree(i)) - own[i]) * (0.5 * share[i]);
            }
            own.swap(next);
        }
        for (size_t i = 0; i < N; ++i) head.P[i] = base[i] + own[i];
    }

    // The surface's open edge, where the masks cut it: ragged, and nothing near it counts.
    Dots rim() const {
        vector<std::array<int, 2>> e;
        for (size_t k = 0; k < ST.size(); k += 3) for (int j = 0; j < 3; ++j) { const int a = ST[k + size_t(j)], b = ST[k + size_t((j + 1) % 3)]; e.push_back({std::min(a, b), std::max(a, b)}); }
        std::sort(e.begin(), e.end());
        vector<V3> at;
        for (size_t i = 0; i < e.size();) { size_t j = i; while (j < e.size() && e[j] == e[i]) ++j; if (j - i == 1) at.push_back(S[size_t(e[i][0])]); i = j; }
        // The grid closes the surface where the masks end, so there is no open edge to find in most scans: there the edge is where
        // the surface turns to clothing, which is neither skin nor hair.
        for (size_t i = 0; i < S.size(); ++i) if (skin[i] < 0.15f && haired[i] < 0.3f) at.push_back(S[i]);
        return Dots(at, 0.01);
    }

    void fit_under_chin() {
        const Jaw jaw(head);
        const Dots edge = rim();
        vector<char> near(S.size());
        side_by_side(int(S.size()), threads, [&](int a, int b) { for (int i = a; i < b; ++i) near[size_t(i)] = edge.nearest(S[size_t(i)], 0.010) < 0.010; });
        Surface cloud, whole;
        cloud.build(S, pieces([&](size_t a, size_t b, size_t c) { return !near[a] && !near[b] && !near[c]; }));
        whole.build(S, ST);
        if (cloud.empty()) return;
        const Cloth cloth(head.N, head.verts, head.edges);
        const size_t n = head.verts.size();
        vector<double> region(n), beyond(n), hold(n);
        side_by_side(int(n), threads, [&](int a, int b) {
            for (int i_ = a; i_ < b; ++i_) {
                const size_t i = size_t(i_);
                const V3 p = head.P[size_t(head.verts[i])];
                region[i] = ramp((jaw(p.x) + 0.010 - p.z) / 0.010);
                const auto h = whole.nearest(p, 0.025);
                beyond[i] = h.tri < 0 || edge.nearest(h.at, 0.006) < 0.006 ? 1 : 0;
            }
        });
        for (int round = 0; round < 6; ++round) {
            const vector<double> was = beyond;
            for (size_t i = 0; i < n; ++i) {
                double sum = 0;
                for (int e = cloth.start[i]; e < cloth.start[i + 1]; ++e) sum += was[size_t(cloth.next[size_t(e)])];
                beyond[i] = std::max(was[i], 0.7 * sum / std::max(cloth.degree(i), 1));
            }
        }
        for (size_t i = 0; i < n; ++i) hold[i] = 0.02 + 100 * std::max(1 - region[i], beyond[i]);
        for (int round = 0; round < 6; ++round) {
            const vector<V3> normal = head.normals();
            vector<double> weight(n, 0), full(n);
            vector<V3> to(n);
            side_by_side(int(n), threads, [&](int a, int b) {
                for (int i_ = a; i_ < b; ++i_) {
                    const size_t i = size_t(i_), v = size_t(head.verts[i]);
                    if (region[i] <= 0) continue;
                    const auto h = cloud.nearest(head.P[v], 0.040);
                    if (h.tri < 0 || dot(cloud.facing[size_t(h.tri)], normal[v]) < 0.3) continue;
                    weight[i] = region[i]; to[i] = h.at - head.P[v];
                }
            });
            vector<double> shift[3];
            for (size_t i = 0; i < n; ++i) full[i] = weight[i] + hold[i];
            for (int c = 0; c < 3; ++c) {
                vector<double> b(n);
                for (size_t i = 0; i < n; ++i) b[i] = weight[i] * (c == 0 ? to[i].x : c == 1 ? to[i].y : to[i].z);
                cloth.solve(full, 3, 14, b, shift[c]);
            }
            for (size_t i = 0; i < n; ++i) { V3& p = head.P[size_t(head.verts[i])]; p = p + V3{shift[0][i], shift[1][i], shift[2][i]}; }
        }
    }

    void measure_face() {
        vector<V3> marks;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) marks.push_back(head.mark(l));
        const Dots spots(marks, 0.012);
        Surface whole;
        whole.build(S, ST);
        vector<double> far;
        for (int v : tpl->skin) if (spots.nearest(head.P[size_t(v)], 0.012) < 0.012) far.push_back(whole.nearest(head.P[size_t(v)], 0.03).far);
        rep.surface_mm = middle_of(far) * 1000;
    }

    // ---- the skin

    using Texels = TexelMap;
    Texels texels(const vector<int>& part, int size) const {
        Texels o;
        o.tpl = tpl;
        o.tri.assign(size_t(size) * size_t(size), -1);
        o.w.assign(o.tri.size() * 2, 0);
        double least = 1e9;             // the back of the head lies on the texture's second tile: u from 1 to 2
        for (int t : part) for (int j = 0; j < 3; ++j) least = std::min(least, double(tpl->uv[2 * size_t(tpl->tri_corners[3 * size_t(t) + size_t(j)])]));
        const double tile = std::floor(least + 1e-4);
        for (int t : part) {
            double x[3], y[3];
            for (int j = 0; j < 3; ++j) { const float* uv = &tpl->uv[2 * size_t(tpl->tri_corners[3 * size_t(t) + size_t(j)])]; x[j] = (uv[0] - tile) * size - 0.5; y[j] = (1.0 - uv[1]) * size - 0.5; }
            const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-12) continue;
            const int c0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}))), 0), c1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}))), size - 1);
            const int r0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}))), 0), r1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}))), size - 1);
            for (int r = r0; r <= r1; ++r) for (int c = c0; c <= c1; ++c) {
                const double b0 = ((x[1] - c) * (y[2] - r) - (x[2] - c) * (y[1] - r)) / area, b1 = ((x[2] - c) * (y[0] - r) - (x[0] - c) * (y[2] - r)) / area;
                if (b0 < -1e-9 || b1 < -1e-9 || b0 + b1 > 1 + 1e-9) continue;
                const size_t at = size_t(r) * size_t(size) + size_t(c);
                o.tri[at] = t; o.w[2 * at] = float(b0); o.w[2 * at + 1] = float(b1);
            }
        }
        return o;
    }
    template <class T> T mixed(const Texels& x, size_t at, const vector<T>& v) const { return x.mixed(at, v); }

    // A frame's hair made wider by `by` metres on the head, and its border soft: the segmenter's cells are coarse, and the roots, the
    // loose strands and their shadow lie just outside what it calls hair. 0..1, half size.
    vector<float> wide_hair(size_t k, double by) const {
        const int w = m.hw, h = m.hh;
        const V3 middle = cams[k].to((head.mark(10) + head.mark(152)) * 0.5);
        const int r = std::max(1, int(std::lround(f / 2 * by / std::max(middle.z, 0.05))));
        vector<float> a(size_t(w) * size_t(h)), b(a.size());
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) a[size_t(y) * size_t(w) + size_t(x)] = float(clamp01((m.frames[k].part_at(0, x, y) / 255.0 - 0.12) / 0.3));
        auto lines = [&](bool across, const std::function<void(const float*, float*, int, int)>& work, const vector<float>& from, vector<float>& to) {
            side_by_side(across ? h : w, threads, [&](int p, int q) { for (int i = p; i < q; ++i) { const size_t at = across ? size_t(i) * size_t(w) : size_t(i); work(&from[at], &to[at], across ? w : h, across ? 1 : w); } });
        };
        auto widest = [&](const float* from, float* to, int n, int step) {
            for (int i = 0; i < n; ++i) { float v = 0; for (int j = std::max(0, i - r); j <= std::min(n - 1, i + r); ++j) v = std::max(v, from[long(j) * step]); to[long(i) * step] = v; }
        };
        const int s = std::max(1, r / 2);
        auto soft = [&](const float* from, float* to, int n, int step) {
            double sum = 0; int count = 0;
            for (int j = 0; j < std::min(n, s); ++j) { sum += from[long(j) * step]; ++count; }
            for (int i = 0; i < n; ++i) {
                if (i + s < n) { sum += from[long(i + s) * step]; ++count; }
                if (i - s - 1 >= 0) { sum -= from[long(i - s - 1) * step]; --count; }
                to[long(i) * step] = float(sum / count);
            }
        };
        lines(true, widest, a, b); lines(false, widest, b, a);
        for (int round = 0; round < 2; ++round) { lines(true, soft, a, b); lines(false, soft, b, a); }
        return a;
    }

    // The frame from about the front in which most of the irises shows between the lids, sharply.
    size_t eyes_seen(size_t otherwise) const {
        size_t best = otherwise;
        double most = 0;
        for (size_t k = 0; k < cams.size(); ++k) {
            if (!good[k] || std::fabs(yaw[k]) > 14 || std::fabs(up[k]) > 20) continue;
            const float* l = m.frames[k].marks.data();
            auto apart = [&](int a, int b) { return std::hypot(double(l[2 * a] - l[2 * b]), double(l[2 * a + 1] - l[2 * b + 1])); };
            double seen = 1e9;                      // of the eye that is less open: the lids' gap over the iris' width
            for (auto& e : {std::array<int, 4>{159, 145, 469, 471}, std::array<int, 4>{386, 374, 474, 476}}) seen = std::min(seen, apart(e[0], e[1]) / std::max(apart(e[2], e[3]), 1.0));
            const double score = std::pow(std::min(seen, 0.95), 2) * apart(469, 471) * std::sqrt(double(m.frames[k].sharpness)) * std::exp(-0.5 * yaw[k] * yaw[k] / 64);
            if (score > most) { most = score; best = k; }
        }
        return best;
    }

    void paint(const std::string& static_dir, const std::string& out_dir) {
        const double level = up[size_t(fitting[0])];
        const int front = fitting[0];
        painting = {front};
        auto take = [&](int k) { if (k >= 0 && std::find(painting.begin(), painting.end(), k) == painting.end()) painting.push_back(k); };
        const auto side = [&](double way, double height, double reach) {       // (the whole turn may have been filmed from higher)
            int k = seen_from(way, height, reach);
            for (double other : {14.0, 24.0}) if (k < 0) k = seen_from(way, other, reach);
            return k;
        };
        take(side(35, std::min(level, 12.0), 15)); take(side(-35, std::min(level, 12.0), 15));
        take(side(60, 0, 20)); take(side(-60, 0, 20));
        int low = -1;                           // the lowest camera: under the chin
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && std::fabs(yaw[k]) < 28 && (low < 0 || std::fabs(up[k] + 25) - m.frames[k].sharpness < std::fabs(up[size_t(low)] + 25) - m.frames[size_t(low)].sharpness)) low = int(k);
        take(low);
        rep.skin_views = int(painting.size());

        const size_t count = painting.size(), half = size_t(m.hw) * size_t(m.hh);
        vector<avc_texture_view> views(count);
        vector<vector<float>> marks(count), bare(count), strands(count);
        vector<vector<unsigned char>> pictures(count);
        vector<V3> land(AVC_LANDMARKS);
        for (int l = 0; l < AVC_LANDMARKS; ++l) land[size_t(l)] = head.mark(l);
        double brows = -1e9;
        for (int l : {70, 63, 105, 66, 107, 336, 296, 334, 293, 300}) brows = std::max(brows, land[size_t(l)].z);
        brows += 0.004;
        for (size_t i = 0; i < count; ++i) {
            const size_t k = size_t(painting[i]);
            const Frame& fr = m.frames[k];
            // MediaPipe's own landmarks where it is sure (the eyes are read from them), the finished head's elsewhere. Not every
            // landmark has a place on the head: the strays go to the middle of their eye's sound ones, or of the face's.
            if (std::fabs(yaw[k]) < 40 && up[k] > -20) marks[i] = fr.marks;
            else {
                marks[i].resize(2 * AVC_LANDMARKS);
                double sum[2] = {0, 0}; int n = 0;
                for (int l = 0; l < AVC_LANDMARKS; ++l) {
                    const V3 q = cams[k].to(land[size_t(l)]);
                    marks[i][2 * size_t(l)] = float(f * q.x / q.z + cx + 0.5); marks[i][2 * size_t(l) + 1] = float(f * q.y / q.z + cy + 0.5);
                    if (tpl->valid[size_t(l)]) { sum[0] += marks[i][2 * size_t(l)]; sum[1] += marks[i][2 * size_t(l) + 1]; ++n; }
                }
                for (int l = 0; l < AVC_LANDMARKS; ++l) if (!tpl->valid[size_t(l)]) for (int c = 0; c < 2; ++c) marks[i][2 * size_t(l) + size_t(c)] = float(sum[c] / std::max(n, 1));
                for (auto& ring : EYE_RINGS) {
                    double at[2] = {0, 0}; int sound = 0;
                    for (int l : ring) if (tpl->valid[size_t(l)]) { at[0] += marks[i][2 * size_t(l)]; at[1] += marks[i][2 * size_t(l) + 1]; ++sound; }
                    if (sound) for (int l : ring) if (!tpl->valid[size_t(l)]) for (int c = 0; c < 2; ++c) marks[i][2 * size_t(l) + size_t(c)] = float(at[c] / sound);
                }
            }
            bare[i].resize(half); strands[i].resize(half);
            for (int y = 0; y < m.hh; ++y) for (int x = 0; x < m.hw; ++x) {
                const size_t q = size_t(y) * size_t(m.hw) + size_t(x);
                bare[i][q] = std::min((fr.part_at(1, x, y) + fr.part_at(2, x, y)) / 255.0f, 1.0f); strands[i][q] = fr.part_at(0, x, y) / 255.0f;
            }
            // Above the brows what lies near hair counts as hair (its roots and shadow stayed on the bald forehead as marks and as a
            // line); below them the mask is left alone, for the beard.
            const vector<float> wide = wide_hair(k, 0.006);
            const Camera& c = cams[k];
            const V3 eye = c.eye();
            side_by_side(m.hh, threads, [&](int r0, int r1) {
                for (int y = r0; y < r1; ++y) for (int x = 0; x < m.hw; ++x) {
                    const size_t q = size_t(y) * size_t(m.hw) + size_t(x);
                    if (wide[q] <= strands[i][q] || !(depth[k][q] > 0)) continue;
                    const double u = (2 * x + 0.5 - cx) / f, v = (2 * y + 0.5 - cy) / f;
                    const double height = eye.z + depth[k][q] * (c.R[2] * u + c.R[5] * v + c.R[8]);
                    strands[i][q] = std::max(strands[i][q], float(wide[q] * ramp((height - brows) / 0.008)));
                }
            });
            avc_texture_view v = {};
            v.width = m.width; v.height = m.height;
            v.fx = v.fy = f; v.cx = cx + 0.5; v.cy = cy + 0.5;
            v.R = cams[k].R; v.t = cams[k].t;
            pictures[i] = fr.whole(m.width, m.height);
            v.pixels = pictures[i].data(); v.channels = 3;
            v.landmarks = marks[i].data();
            v.skin_mask = bare[i].data(); v.hair_mask = strands[i].data();
            v.mw = v.hw = m.hw; v.mh = v.hh = m.hh;
            views[i] = v;
        }
        vector<float> points(size_t(head.N) * 3);
        for (size_t i = 0; i < size_t(head.N); ++i) { points[3 * i] = float(head.P[i].x); points[3 * i + 1] = float(head.P[i].y); points[3 * i + 2] = float(head.P[i].z); }
        avc_texture_options o = avc_default_texture_options();
        o.reach = 0.075;
        o.below_chin = 0.022;
        o.below_fade = 0.022;
        o.detail_sigma = 8;
        o.plain_tone = 1;               // the tone follows the skin beside it in tone_by_place
        avc_texture tex = {};
        char why[256] = "";
        auto must = [&](int failed) { if (failed) { avc_texture_free(&tex); throw std::runtime_error(why); } };
        must(avc_bake_texture(tpl, points.data(), views.data(), int(count), &o, &tex, why, sizeof(why)));
        rep.coverage = tex.coverage;
        vector<unsigned char> back;
        const int back_size = 512;
        try {
            lift_jaw(tex);
            tone_by_place(tex, back, back_size);
            ear_colour(tex);
        } catch (...) { avc_texture_free(&tex); throw; }
        // The eyes are read from the frame that shows them best, which need not be the one the skin's front comes from.
        avc_texture_view look = views[0];
        const size_t open = eyes_seen(size_t(front));
        const vector<unsigned char> open_picture = m.frames[open].whole(m.width, m.height);
        look.pixels = open_picture.data(); look.landmarks = m.frames[open].marks.data();
        look.R = cams[open].R; look.t = cams[open].t;
        look.skin_mask = look.hair_mask = nullptr;
        float iris[3];
        avc_iris_color(&look, 1, iris);
        std::remove((out_dir + "/iris.rgba").c_str());                      // of an earlier making
        must(avc_write_avatar(tpl, points.data(), tex.rgb, tex.size, tex.skin_tone, iris, static_dir.c_str(), out_dir.c_str(), why, sizeof(why)));
        int picture = 0;
        must(avc_add_eyes(tpl, points.data(), &look, 1, out_dir.c_str(), &picture, why, sizeof(why)));
        avc_skin_grain_options g = avc_default_skin_grain_options();
        g.back_base = back.data();
        g.back_size = back_size * 2;
        g.back_base_size = back_size;
        must(avc_add_skin_grain(&tex, &g, static_dir.c_str(), out_dir.c_str(), nullptr, why, sizeof(why)));
        reached.assign(tex.reached, tex.reached + size_t(tex.size) * size_t(tex.size));
        texture_size = tex.size;
        avc_texture_free(&tex);
    }
    vector<unsigned char> reached;
    int texture_size = 0;

    // The lids at rest and the gums (tools/avatar_from_video.py rest_lids, tools/teeth_from_video.py): two lines in the avatar's job.
    // The template leaves every avatar's eyes as far open as its own; how far open the person's are, the lids' gap over the eye's width, is
    // read from the frames that see the face from straight on, of those that look into the lens the more open end (a lid follows the eye down,
    // and a frame shows the lids lower than they rest, never higher). The Mac draws the avatar with more and more of the blink and has
    // MediaPipe measure the pictures; here the eyeball that shows between the lids is measured on the avatar's own mesh, and what MediaPipe
    // says of so much is known (0.050 + 0.52 of it: seven avatars, 35 pictures, within 0.02).
    void rest(const std::string& static_dir, const std::string& out_dir) {
        vector<double> ahead, looking;
        for (size_t k = 0; k < cams.size(); ++k) {
            const Frame& fr = m.frames[k];
            if (!fr.face || !good[k] || std::fabs(yaw[k]) >= 15 || std::fabs(up[k]) >= 12) continue;
            ahead.push_back(eyes_open(fr.marks.data()));
            if (fr.gaze && into_lens(fr.eyes)) looking.push_back(ahead.back());
        }
        for (auto& l : m.looks) { ahead.push_back(l.open); if (l.lens) looking.push_back(l.open); }
        rep.eye_frames = int(ahead.size()); rep.looking = int(looking.size());
        const double person = looking.size() >= 3 ? percentile(looking, 0.9) : ahead.size() >= 3 ? percentile(ahead, 0.75) : 0;
        rep.eyes_person = person;

        const vector<float> at = read_floats(out_dir + "/positions.f32"), moves = read_floats(static_dir + "/deltas.f32");
        vector<uint32_t> index;
        { std::ifstream in(static_dir + "/indices.u32", std::ios::binary | std::ios::ate); index.resize(size_t(std::max<std::streamoff>(in.tellg(), 0)) / 4); in.seekg(0); in.read(reinterpret_cast<char*>(index.data()), std::streamsize(index.size() * 4)); }
        struct Part { std::string name; size_t from, count; };
        vector<Part> parts;
        { std::ifstream in(static_dir + "/parts.txt"); std::string line, name, kind; size_t from, count; while (std::getline(in, line)) { std::istringstream words(line); if (words >> name >> kind >> from >> count && from + count <= index.size()) parts.push_back({name, from, count}); } }
        vector<size_t> blinks;
        { std::ifstream in(static_dir + "/blendshapes.txt"); std::string name; for (size_t k = 0; in >> name; ++k) if (name == "eyeBlinkLeft" || name == "eyeBlinkRight") blinks.push_back(k); }
        const size_t n = at.size() / 3;
        for (size_t b : blinks) if ((b + 1) * n * 3 > moves.size()) return;
        for (uint32_t v : index) if (v >= n) return;
        const auto place = [&](uint32_t v, double dose) {
            V3 p = {at[3 * v], at[3 * v + 1], at[3 * v + 2]};
            for (size_t b : blinks) { const float* d = &moves[(b * n + v) * 3]; p = p + V3{d[0], d[1], d[2]} * dose; }
            return p * 1000;
        };
        std::ostringstream lines;
        lines.setf(std::ios::fixed); lines.precision(3);

        // The mesh lies as the renderer's: x to the side, y up, z to the camera. Each eye is looked at from straight ahead, 0.3 mm a cell.
        V3 centre[2];
        const Part* skin_part = nullptr;
        for (auto& p : parts) if (p.name == "M_Face") skin_part = &p;
        const double CELL = 0.3, WIDE = 20, TALL = 12;
        const int W = int(2 * WIDE / CELL), H = int(2 * TALL / CELL);
        const auto seen = [&](const vector<const Part*>& of, V3 c, double dose) {
            vector<double> nearest(size_t(W) * size_t(H), -1e9);
            for (const Part* p : of) for (size_t t = p->from; t + 2 < p->from + p->count; t += 3) {
                V3 q[3];
                bool near = false;
                for (size_t j = 0; j < 3; ++j) { q[j] = place(index[t + j], dose); near = near || (std::fabs(q[j].x - c.x) < WIDE && std::fabs(q[j].y - c.y) < TALL && q[j].z > c.z - 6); }
                if (!near) continue;
                double u[3], v[3];
                for (int j = 0; j < 3; ++j) { u[j] = (q[j].x - c.x + WIDE) / CELL; v[j] = (q[j].y - c.y + TALL) / CELL; }
                const double area = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
                if (std::fabs(area) < 1e-9) continue;
                for (int y = std::max(int(std::ceil(std::min({v[0], v[1], v[2]}))), 0); y <= std::min(int(std::max({v[0], v[1], v[2]})), H - 1); ++y)
                    for (int x = std::max(int(std::ceil(std::min({u[0], u[1], u[2]}))), 0); x <= std::min(int(std::max({u[0], u[1], u[2]})), W - 1); ++x) {
                        const double b = ((x - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (y - v[0])) / area, d = ((u[1] - u[0]) * (y - v[0]) - (x - u[0]) * (v[1] - v[0])) / area;
                        if (b < -1e-6 || d < -1e-6 || b + d > 1 + 1e-6) continue;
                        double& z = nearest[size_t(y) * size_t(W) + size_t(x)];
                        z = std::max(z, q[0].z * (1 - b - d) + q[1].z * b + q[2].z * d);
                    }
            }
            return nearest;
        };
        const double DOSES[5] = {0, 0.15, 0.3, 0.45, 0.6};
        double open[5] = {0, 0, 0, 0, 0};
        int eyes = 0;
        for (int side = 0; side < 2; ++side) {
            const std::string name = side ? "M_ScleraRight:" : "M_ScleraLeft:";
            vector<const Part*> ball;
            V3 white; size_t count = 0;
            for (auto& p : parts) if (p.name.compare(0, name.size(), name) == 0) {
                ball.push_back(&p);
                if (p.name != name + "sclera") continue;
                std::vector<char> met(n, 0);
                for (size_t t = p.from; t < p.from + p.count; ++t) if (!met[index[t]]) { met[index[t]] = 1; white = white + place(index[t], 0); ++count; }
            }
            if (!count || !skin_part || blinks.size() != 2) return;
            centre[side] = white * (1.0 / double(count));
            const vector<double> eye = seen(ball, centre[side], 0);
            int from = -1, to = -1;
            for (int d = 0; d < 5; ++d) {
                const vector<double> lids = seen({skin_part}, centre[side], DOSES[d]);
                vector<int> column(size_t(W), 0);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const size_t q = size_t(y) * size_t(W) + size_t(x); column[size_t(x)] += eye[q] > -1e8 && eye[q] > lids[q]; }
                if (!d) for (int x = 0; x < W; ++x) if (column[size_t(x)] > 2) { if (from < 0) from = x; to = x; }
                if (from < 0) break;
                for (double share : {0.3, 0.4, 0.6, 0.7}) open[d] += column[size_t(from + share * (to - from + 1))] / double(to - from + 1) / 8;
            }
            eyes += from >= 0;
        }
        if (eyes == 2) {
            for (double& o : open) o = 0.050 + 0.52 * o;
            rep.eyes_avatar = open[0];
            // (Where the ball stands out through the lids it shows whatever the lids do: one person's measure stayed at 0.37 from no blink to
            // the most, and the eyes were left all but shut. By 0.6 of the blink it falls by 0.05 otherwise.)
            const bool follows = open[0] - open[4] > 0.02;
            if (person > 0 && person < open[0] && follows) {
                double dose = 0.6;
                for (int d = 0; d < 4; ++d) if (person > open[d + 1]) { dose = DOSES[d] + 0.15 * (open[d] - person) / std::max(open[d] - open[d + 1], 1e-9); break; }
                rep.lids = dose;
                if (dose > 0.01) lines << "rest eyeBlinkLeft " << dose << "\nrest eyeBlinkRight " << dose << "\n";
            }
        }

        // The gums: the 80th percentile of the frames (the lips bared furthest, without the odd frame), and the gum under the lip's edge.
        rep.teeth_frames = int(m.bare[0].size());
        if (rep.teeth_frames >= 5) {
            const double pupils = length(centre[0] - centre[1]);
            for (int j = 0; j < 2; ++j) rep.teeth_mm[j] = percentile(m.bare[j], 0.8) * pupils + 0.5;
            lines << "teeth " << rep.teeth_mm[0] << " " << rep.teeth_mm[1] << "\n";
        }
        if (lines.str().empty()) return;
        std::ofstream job(out_dir + "/avatar.job", std::ios::app);
        job << lines.str();
        if (!job) throw std::runtime_error("the avatar's job could not be written");
    }
    static double percentile(vector<double> v, double share) {          // between the two nearest: there may be few
        std::sort(v.begin(), v.end());
        const double at = share * double(v.size() - 1);
        const size_t k = size_t(at), next = std::min(k + 1, v.size() - 1);
        return v[k] + (at - double(k)) * (v[next] - v[k]);
    }
    static vector<float> read_floats(const std::string& path) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in) throw std::runtime_error("cannot read " + path);
        vector<float> v(size_t(in.tellg()) / 4);
        in.seekg(0);
        in.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4));
        return v;
    }

    // What the frames' masks say of every place of a surface, from those that see it.
    void mark(HairSurface& s, const vector<int>& views) const {
        s.hair.assign(s.P.size(), 0); s.skin.assign(s.P.size(), 0); s.seen.assign(s.P.size(), 0);
        side_by_side(int(s.P.size()), threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                double sum[3] = {0, 0, 0}, weight = 0;
                for (int k : views) {
                    const Camera& c = cams[size_t(k)];
                    const V3 q = c.to(s.P[size_t(i)]);
                    if (q.z < 0.02) continue;
                    const int x = int(std::lround(f / 2 * q.x / q.z + (cx + 0.5) / 2 - 0.5)), y = int(std::lround(f / 2 * q.y / q.z + (cy + 0.5) / 2 - 0.5));
                    if (x < 2 || y < 2 || x >= m.hw - 2 || y >= m.hh - 2) continue;
                    const size_t at = size_t(y) * size_t(m.hw) + size_t(x);
                    const float d = s.depth[size_t(k)][at];
                    if (!(d > 0) || std::fabs(d - q.z) > 0.004) continue;
                    const double facing = dot(unit(c.eye() - s.P[size_t(i)]), s.N[size_t(i)]);
                    if (facing < 0.2) continue;
                    // (A bow is hair to most frames and clothes to some: these say little against it.)
                    const double says = m.frames[size_t(k)].mask[at] == AVC_SCAN_COVERED ? 0.3 * facing : facing;
                    for (int j = 0; j < 3; ++j) sum[j] += says * m.frames[size_t(k)].part_at(j, x, y) / 255.0;
                    weight += says;
                }
                if (weight <= 0) continue;
                s.hair[size_t(i)] = float(sum[0] / weight); s.skin[size_t(i)] = float(clamp01((sum[1] + sum[2] - sum[0]) / weight)); s.seen[size_t(i)] = 1;
            }
        });
    }

    // Whether the hair hangs below the jaw: how much of it lies more than 5 cm under the ears (tools/hair_from_capture.py says the same).
    bool long_hair() const {
        double lobe = 1e9;
        const vector<char> ears = head.ears();
        for (int v : head.verts) if (ears[size_t(v)]) lobe = std::min(lobe, head.P[size_t(v)].z);
        size_t all = 0, low = 0;
        for (size_t i = 0; i < S.size(); ++i) if (haired[i] > 0.5f) { ++all; low += S[i].z < lobe - 0.05; }
        return double(low) > 0.08 * double(std::max<size_t>(all, 1));
    }

    // Whether the upright head was filmed from all round: no gap wider than 40 degrees between the frames whose camera was found.
    bool all_round() const {
        vector<double> at;
        for (size_t k = 0; k < cams.size(); ++k) if ((good[k] || away[k]) && std::fabs(up[k]) < 40) at.push_back(yaw[k]);
        if (at.size() < 12) return false;
        std::sort(at.begin(), at.end());
        double gap = at.front() + 360 - at.back();
        for (size_t i = 1; i < at.size(); ++i) gap = std::max(gap, at[i] - at[i - 1]);
        return gap < 40;
    }

    // Short hair filmed all round: the camera's walk behind the head is one take, and what other frames show of those sides was filmed at another
    // moment, when the hair lay otherwise. Measured from both, the two were a step apart, and the hair torn behind the ear. 1: a frame that
    // looks from where the walk went, and is none of it.
    vector<char> of_another_take() const {
        vector<char> out(cams.size(), 0);
        vector<int> run, best;
        double span = 0;
        const auto end = [&] {
            double from = 0, to = 0, sum = 0;
            for (size_t i = 1; i < run.size(); ++i) { sum += std::remainder(yaw[size_t(run[i])] - yaw[size_t(run[i - 1])], 360.0); from = std::min(from, sum); to = std::max(to, sum); }
            if (to - from > span) { span = to - from; best = run; }
            run.clear();
        };
        for (size_t k = 0; k < cams.size(); ++k) {              // (the frames are in the order of their time)
            if (!away[k]) continue;
            if (!run.empty() && m.frames[k].seconds - m.frames[size_t(run.back())].seconds > 3) end();
            run.push_back(int(k));
        }
        end();
        if (span < 150) return out;
        for (size_t k = 0; k < cams.size(); ++k) {
            if ((!good[k] && !away[k]) || std::find(best.begin(), best.end(), int(k)) != best.end()) continue;
            for (size_t i = 1; i < best.size() && !out[k]; ++i) {
                const double a = yaw[size_t(best[i - 1])], step = std::remainder(yaw[size_t(best[i])] - a, 360.0), at = std::remainder(yaw[k] - a, 360.0);
                out[k] = step >= 0 ? at >= 0 && at <= step : at <= 0 && at >= step;
            }
        }
        return out;
    }

    // A crop seen from all round is a smooth thing behind the ears: what stands out of it by more than two millimetres, or lies as much
    // below it, over no more than a finger's width is where two frames did not agree.
    void smooth_back(HairSurface& s) const {
        const vector<char> ear = head.ears();
        double middle = 0; int n = 0;
        for (int v : head.verts) if (ear[size_t(v)]) { middle += head.P[size_t(v)].y; ++n; }
        middle /= std::max(n, 1);
        // First the thick ones, a horn on the crown some centimetre long, against two centimetres about them; then the fine ones.
        for (int round = 0; round < 4; ++round) {
            const bool coarse = round < 2;
            const double about = coarse ? 0.022 : 0.010, most = coarse ? 0.0035 : 0.0015;
            const vector<V3> was = s.P;
            vector<V3> some, way;
            for (size_t i = 0; i < was.size(); i += coarse ? 7 : 1) { some.push_back(was[i]); way.push_back(s.N[i]); }
            const Dots dots(some, coarse ? 0.012 : 0.008);
            side_by_side(int(was.size()), threads, [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    const V3 p = was[size_t(i)];
                    const double here = ramp((p.y - middle) / 0.01);
                    if (here <= 0) continue;
                    V3 at, up; double m = 0;
                    dots.within(p, about, [&](int j) { if (!coarse && dot(way[size_t(j)], s.N[size_t(i)]) < -0.2 && length(some[size_t(j)] - p) > 0.004) return; at = at + some[size_t(j)]; up = up + way[size_t(j)]; m += 1; });
                    if (m < 12) continue;
                    up = unit(up);
                    const double off = dot(p - at * (1 / m), up);
                    if (std::fabs(off) > most) s.P[size_t(i)] = p - up * (here * (off - (off > 0 ? most : -most)));
                }
            });
        }
    }

    // The head's surface once more, with the frames of the bent head and of the head turned away among its views: short hair falls forwards
    // when the head is bent, so of this one only the top and the back are taken, where the upright head's has nothing.
    // Long hair hardly moves on the head itself, but what hangs does: there this surface gives all of the hair, and of the bent
    // head it has a few frames only, for the crown.
    bool measure_top(HairSurface& s, bool longer, bool hangs) {
        const vector<char> left_out = longer && !hangs ? of_another_take() : vector<char>(cams.size(), 0);
        const int MOST = longer ? opt.surface_views : opt.surface_views * 2 / 3, BENT = longer ? 6 : MOST;
        int bent = 0;
        vector<int> views;
        vector<V3> way(cams.size());
        const V3 middle = {0, 0.05, 0.04};
        for (size_t k = 0; k < cams.size(); ++k) way[k] = unit(cams[k].eye() - middle);
        vector<double> gap(cams.size(), 1e9);
        int at = -1;
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && (at < 0 || way[k].y < way[size_t(at)].y)) at = int(k);
        while (at >= 0 && int(views.size()) < MOST) {
            views.push_back(at);
            bent += top[size_t(at)];
            int far = -1;
            for (size_t k = 0; k < cams.size(); ++k) {
                if (left_out[k] || (!good[k] && !away[k] && !(top[k] && bent < BENT))) continue;
                gap[k] = std::min(gap[k], length(way[k] - way[size_t(at)]));
                if (gap[k] > 0 && (far < 0 || gap[k] * (top[k] ? 1.5 : 1) > gap[size_t(far)] * (top[size_t(far)] ? 1.5 : 1))) far = int(k);
            }
            at = far;
        }
        vector<avc_scan_view> list;
        for (int k : views) {
            const Frame& fr = m.frames[size_t(k)];
            avc_scan_view v = {};
            v.rgb = fr.small.data(); v.mask = fr.mask.data(); v.width = m.hw; v.height = m.hh;
            v.fx = v.fy = f / 2; v.cx = (cx + 0.5) / 2 - 0.5; v.cy = (cy + 0.5) / 2 - 0.5;
            std::copy(cams[size_t(k)].R, cams[size_t(k)].R + 9, v.R);
            std::copy(cams[size_t(k)].t, cams[size_t(k)].t + 3, v.t);
            v.picture = k + 1;
            list.push_back(v);
        }
        avc_scan_options o = avc_scan_default_options();
        if (!opt.thorough) { o.neighbours = 4; o.iterations = 2; o.window = 4; }
        o.grid = opt.surface_grid;
        o.threads = threads;
        o.memory = measured.get();
        o.covered = longer;
        avc_scan_mesh mesh = {};
        char why[256] = "";
        if (avc_scan_head(list.data(), int(list.size()), &o, &mesh, nullptr, why, sizeof(why)) != 0) return false;
        measured.reset();
        for (int i = 0; i < mesh.vertex_count; ++i) { s.P.push_back({mesh.positions[3 * i], mesh.positions[3 * i + 1], mesh.positions[3 * i + 2]}); s.N.push_back({mesh.normals[3 * i], mesh.normals[3 * i + 1], mesh.normals[3 * i + 2]}); }
        s.T.assign(mesh.triangles, mesh.triangles + 3 * mesh.triangle_count);
        avc_scan_mesh_free(&mesh);
        if (s.T.size() < 3000) return false;
        if (longer && !hangs) smooth_back(s);
        s.depth.assign(cams.size(), {});
        side_by_side(int(cams.size()), threads, [&](int a, int b) { for (int k = a; k < b; ++k) if (!left_out[size_t(k)] && (good[size_t(k)] || away[size_t(k)] || (top[size_t(k)] && (!longer || std::find(views.begin(), views.end(), k) != views.end())))) draw_depth(s.P, s.T, cams[size_t(k)], f / 2, (cx + 0.5) / 2 - 0.5, (cy + 0.5) / 2 - 0.5, m.hw, m.hh, s.depth[size_t(k)]); });
        mark(s, views);
        return true;
    }

    // The hair is laid on what the skin's step has written. When it cannot be made, the avatar stays without.
    void dress(const std::string& out_dir) {
        HairSurface front, above;
        front.P = S; front.N = SN; front.T = ST;
        front.depth = std::move(depth);                         // (nothing after this looks at them)
        vector<int> all;
        for (size_t k = 0; k < cams.size(); ++k) if (good[k]) all.push_back(int(k)); else front.depth[k].clear();
        mark(front, all);
        const bool hangs = long_hair(), longer = hangs || all_round();
        const bool has_top = rep.top_placed >= 6 && measure_top(above, longer, hangs), whole = longer && has_top;
        vector<unsigned char> picture[2];
        int size[2] = {texture_size, 1024};
        const std::string names[2] = {out_dir + "/M_Face.rgba", out_dir + "/M_BackHead.rgba"};
        for (int k = 0; k < 2; ++k) {
            picture[k].resize(size_t(size[k]) * size_t(size[k]) * 4);
            FILE* in = std::fopen(names[k].c_str(), "rb");
            const size_t got = in ? std::fread(picture[k].data(), 1, picture[k].size(), in) : 0;
            if (in) std::fclose(in);
            if (got != picture[k].size()) return;
        }
        const Texels face = texels(tpl->skin_tris, size[0]), back = texels(tpl->skin_extra_tris, size[1]);
        const HairInput in = {&m, &head, &cams, f, cx, cy, fitting[0], whole ? &above : &front, has_top && !whole ? &above : nullptr, &face, &back, &reached, out_dir, threads, longer, &top, whole && !hangs};
        const HairOutcome hair = make_hair(in, picture, size);
        if (!hair.made) return;
        // Past the parts' edges the colour, and how much of it is skin, go on: the drawing blends neighbouring texels.
        for (int k = 0; k < 2; ++k) {
            const Texels& on = k ? back : face;
            vector<char> has(on.tri.size());
            for (size_t i = 0; i < has.size(); ++i) has[i] = on.tri[i] >= 0;
            for (int round = 0; round < 8; ++round) {
                const vector<char> was = has;
                for (int y = 0; y < size[k]; ++y) for (int x = 0; x < size[k]; ++x) {
                    const size_t at = size_t(y) * size_t(size[k]) + size_t(x);
                    if (was[at]) continue;
                    const int near[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
                    for (auto& q : near) {
                        if (q[0] < 0 || q[1] < 0 || q[0] >= size[k] || q[1] >= size[k]) continue;
                        const size_t from = size_t(q[1]) * size_t(size[k]) + size_t(q[0]);
                        if (!was[from]) continue;
                        std::copy(&picture[k][4 * from], &picture[k][4 * from] + 4, &picture[k][4 * at]);
                        has[at] = 1;
                        break;
                    }
                }
            }
            FILE* o = std::fopen(names[k].c_str(), "wb");
            if (!o) throw std::runtime_error("the avatar cannot be written");
            std::fwrite(picture[k].data(), 1, picture[k].size(), o);
            std::fclose(o);
        }
        FILE* job = std::fopen((out_dir + "/avatar.job").c_str(), "ab");
        if (!job) throw std::runtime_error("the avatar cannot be written");
        std::fwrite(hair.lines.data(), 1, hair.lines.size(), job);
        std::fclose(job);
        rep.hair = hair.cap ? 2 : 1;
        rep.hair_triangles = hair.triangles;
    }

    // The edge of the jaw and what lies under it turn away from the room's light, and the frames show them dark: laid on the skin, that
    // is a black band along the beard that stays whatever light the avatar stands in. There the picture is made as bright as
    // the skin or the beard a little higher up on the same side of the face, less a little; its hairs stay, since a place
    // is raised by what lies about it, not by itself. What was dark is also the video's noise, in colour above all: raised, it
    // came out purple and green. So the colour there is that of the skin and beard higher up, and the contrast a third less.
    void lift_jaw(avc_texture& tex) {
        const int size = tex.size;
        const Texels on = texels(tpl->skin_tris, size);
        const Jaw jaw(head);
        const V3 middle = (head.mark(234) + head.mark(454)) * 0.5;
        const int BINS = 48;                            // round the head's upright axis, from ear to ear and a little on
        auto bin = [&](V3 p) { return (std::atan2(p.x - middle.x, middle.y - p.y) + 1.9) / 3.8 * BINS - 0.5; };
        vector<double> above[48];
        V3 colour;                                      // of what lies higher up, over its brightness
        double coloured = 0;
        vector<V3> spots;
        vector<double> light;
        for (int y = 1; y < size; y += 5) for (int x = 1; x < size; x += 5) {
            const size_t at = size_t(y) * size_t(size) + size_t(x);
            if (on.tri[at] < 0 || tex.reached[at] < 60) continue;
            const V3 p = mixed(on, at, head.P);
            const double over = p.z - jaw(p.x);
            if (over > 0.030 || over < -0.05) continue;
            const unsigned char* c = tex.rgb + 3 * at;
            const double l = std::log(0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2] + 4.0);
            spots.push_back(p);
            light.push_back(l);
            const int k = int(std::lround(bin(p)));
            if (over > 0.012 && over < 0.028 && k >= 0 && k < BINS && tex.reached[at] > 200) {
                above[k].push_back(l);
                colour = colour + V3{double(c[0]), double(c[1]), double(c[2])};
                coloured += 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
            }
        }
        if (coloured <= 0) return;
        colour = colour * (1 / coloured);
        // How bright it is higher up, by direction, evened out.
        double wanted[48], known[48];
        for (int k = 0; k < BINS; ++k) { known[k] = std::min(double(above[k].size()) / 40, 1.0); wanted[k] = known[k] > 0 ? middle_of(above[k], 0.4) : 0; }
        for (int round = 0; round < 3; ++round) {
            double w2[48], k2[48];
            for (int k = 0; k < BINS; ++k) {
                double sum = 0, weight = 0;
                for (int j = std::max(k - 2, 0); j <= std::min(k + 2, BINS - 1); ++j) { const double w = known[j] / (1 + std::abs(j - k)); sum += w * wanted[j]; weight += w; }
                w2[k] = weight > 0 ? sum / weight : 0; k2[k] = std::min(weight, 1.0);
            }
            std::copy(w2, w2 + BINS, wanted); std::copy(k2, k2 + BINS, known);
        }
        const Dots near(spots, 0.007);
        const size_t N = size_t(head.N);
        vector<double> raise(N, 0), mean(N, 0);         // by how much, and how bright it is about there now (both logarithms)
        side_by_side(int(head.verts.size()), threads, [&](int from, int to) {
            for (int i = from; i < to; ++i) {
                const size_t v = size_t(head.verts[size_t(i)]);
                const V3 p = head.P[v];
                const double over = p.z - jaw(p.x);
                if (over > 0.022 || over < -0.05) continue;
                const double b = bin(p);
                const int k = std::min(std::max(int(b), 0), BINS - 2);
                const double f = clamp01(b - k), sure = known[k] * (1 - f) + known[k + 1] * f;
                if (b < -0.5 || b > BINS - 0.5 || sure < 0.3) continue;
                double sum = 0; int found = 0;
                near.within(p, 0.007, [&](int j) { sum += light[size_t(j)]; ++found; });
                if (found < 6) continue;
                mean[v] = sum / found;
                const double lack = wanted[k] * (1 - f) + wanted[k + 1] * f + std::log(0.85) - sum / found;
                raise[v] = std::min(std::max(lack, 0.0), std::log(3.2)) * ramp((0.022 - over) / 0.014);
            }
        });
        const Cloth cloth(head.N, head.verts, head.edges);
        for (int round = 0; round < 6; ++round) {
            const vector<double> was = raise;
            for (size_t i = 0; i < cloth.size(); ++i) {
                double sum = 0;
                for (int e = cloth.start[i]; e < cloth.start[i + 1]; ++e) sum += was[size_t(cloth.verts[size_t(cloth.next[size_t(e)])])];
                const size_t v = size_t(cloth.verts[i]);
                raise[v] = 0.5 * was[v] + 0.5 * sum / std::max(cloth.degree(i), 1);
            }
        }
        side_by_side(size, threads, [&](int r0, int r1) {
            for (size_t at = size_t(r0) * size_t(size); at < size_t(r1) * size_t(size); ++at) {
                if (on.tri[at] < 0) continue;
                const double g = mixed(on, at, raise) * tex.reached[at] / 255.0;
                if (g < 0.004) continue;
                unsigned char* to = tex.rgb + 3 * at;
                const double y = 0.2126 * to[0] + 0.7152 * to[1] + 0.0722 * to[2], share = ramp(g / 0.5), m0 = mixed(on, at, mean);
                double l = std::log(y + 4.0);
                if (m0 > 0) l += 0.35 * share * (m0 - l);
                const double bright = std::max(std::exp(l + g) - 4.0, 0.0), k = bright / std::max(y, 1.0), hue[3] = {colour.x, colour.y, colour.z};
                for (size_t c = 0; c < 3; ++c) to[c] = (unsigned char)std::lround(std::min((1 - 0.8 * share) * to[c] * k + 0.8 * share * bright * hue[c], 255.0));
            }
        });
    }

    // The flat tone beyond the frames' reach made to follow the skin beside it.
    void tone_by_place(avc_texture& tex, vector<unsigned char>& back, int back_size) {
        const int size = tex.size;
        const Texels on = texels(tpl->skin_tris, size);
        const double L[3] = {0.2126, 0.7152, 0.0722}, tone[3] = {tex.skin_tone[0], tex.skin_tone[1], tex.skin_tone[2]};
        const double bright = 0.8 * (L[0] * tone[0] + L[1] * tone[1] + L[2] * tone[2]);
        vector<V3> spots, tints;
        for (int y = 1; y < size; y += 6) for (int x = 1; x < size; x += 6) {
            const size_t at = size_t(y) * size_t(size) + size_t(x);
            const unsigned char* c = tex.rgb + 3 * at;
            if (on.tri[at] < 0 || tex.reached[at] < 250 || L[0] * c[0] + L[1] * c[1] + L[2] * c[2] < bright) continue;
            spots.push_back(mixed(on, at, head.P));
            tints.push_back({double(c[0]), double(c[1]), double(c[2])});
        }
        const Dots near(spots, 0.012);
        const Cloth cloth(head.N, head.verts, head.edges);
        const size_t n = head.verts.size();
        vector<double> weight(n), b[3];
        for (auto& c : b) c.resize(n);
        side_by_side(int(n), threads, [&](int from, int to) {
            for (int i_ = from; i_ < to; ++i_) {
                const size_t i = size_t(i_);
                V3 sum; int found = 0;
                near.within(head.P[size_t(head.verts[i])], 0.012, [&](int k) { sum = sum + tints[size_t(k)]; ++found; });
                const bool known = found >= 5;
                const V3 c = known ? sum * (1.0 / found) : V3{tone[0], tone[1], tone[2]};
                weight[i] = 0.003 + (known ? 1000 : 0);
                b[0][i] = 0.003 * tone[0] + (known ? 1000 * c.x : 0); b[1][i] = 0.003 * tone[1] + (known ? 1000 * c.y : 0); b[2][i] = 0.003 * tone[2] + (known ? 1000 * c.z : 0);
            }
        });
        vector<V3> field(size_t(head.N), V3{tone[0], tone[1], tone[2]});
        vector<double> x[3];
        for (int c = 0; c < 3; ++c) cloth.solve(weight, 1, 0, b[c], x[c]);
        for (size_t i = 0; i < n; ++i) field[size_t(head.verts[i])] = {x[0][i], x[1][i], x[2][i]};
        side_by_side(size, threads, [&](int r0, int r1) {
            for (size_t at = size_t(r0) * size_t(size); at < size_t(r1) * size_t(size); ++at) {
                if (on.tri[at] < 0 || tex.reached[at] == 255) continue;
                const V3 c = mixed(on, at, field);
                const double share = 1 - tex.reached[at] / 255.0, d[3] = {c.x - tone[0], c.y - tone[1], c.z - tone[2]};
                for (int k = 0; k < 3; ++k) tex.rgb[3 * at + size_t(k)] = (unsigned char)std::lround(std::min(std::max(tex.rgb[3 * at + size_t(k)] + share * d[k], 0.0), 255.0));
            }
        });
        // The bake left a rim of the one tone round the part, which showed as a line where it meets the back of the head.
        vector<unsigned char> face(tex.rgb, tex.rgb + size_t(size) * size_t(size) * 3);
        vector<char> drawn(size_t(size) * size_t(size));
        for (size_t at = 0; at < drawn.size(); ++at) drawn[at] = on.tri[at] >= 0;
        spread_out(face, drawn, size, 12);
        for (size_t at = 0; at < drawn.size(); ++at) if (drawn[at] && on.tri[at] < 0) std::copy(&face[3 * at], &face[3 * at] + 3, tex.rgb + 3 * at);
        // The back of the head and the neck: a picture of the tone of each place, carried on past the part's edges.
        const Texels behind = texels(tpl->skin_extra_tris, back_size);
        back.assign(size_t(back_size) * size_t(back_size) * 3, 0);
        vector<char> has(size_t(back_size) * size_t(back_size), 0);
        for (size_t at = 0; at < has.size(); ++at) {
            const V3 c = behind.tri[at] >= 0 ? mixed(behind, at, field) : V3{tone[0], tone[1], tone[2]};
            has[at] = behind.tri[at] >= 0;
            const double v[3] = {c.x, c.y, c.z};
            for (int k = 0; k < 3; ++k) back[3 * at + size_t(k)] = (unsigned char)std::lround(std::min(std::max(v[k], 0.0), 255.0));
        }
        spread_out(back, has, back_size, 6);
    }

    // Colours carried outwards, a texel a round, from where there are some.
    static void spread_out(vector<unsigned char>& rgb, vector<char>& has, int size, int rounds) {
        for (int round = 0; round < rounds; ++round) {
            const vector<char> was = has;
            for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
                const size_t at = size_t(y) * size_t(size) + size_t(x);
                if (was[at]) continue;
                const int near[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
                for (auto& q : near) {
                    if (q[0] < 0 || q[1] < 0 || q[0] >= size || q[1] >= size) continue;
                    const size_t from = size_t(q[1]) * size_t(size) + size_t(q[0]);
                    if (!was[from]) continue;
                    for (size_t c = 0; c < 3; ++c) rgb[3 * at + c] = rgb[3 * from + c];
                    has[at] = 1;
                    break;
                }
            }
        }
    }

    // Each ear's colour from the one frame that sees it best: an ear is all folds, and several frames do not agree on it. The frame
    // is brought to the skin beside the ear, and what it does not see of the ear takes the nearest colour it does.
    void ear_colour(avc_texture& tex) {
        const int size = tex.size;
        const Texels on = texels(tpl->skin_tris, size);
        const vector<char> ears = head.ears();
        const vector<V3> normal = head.normals();
        vector<vector<float>> own(cams.size());             // the finished head's own depth in each frame that is tried
        vector<int> skin_faces;
        for (int t : tpl->draw_tris) for (int j = 0; j < 3; ++j) skin_faces.push_back(tpl->tris[3 * size_t(t) + size_t(j)]);
        for (int side = 0; side < 2; ++side) {
            vector<double> share(size_t(head.N), 0);
            vector<int> ear;
            for (int v : head.verts) if (ears[size_t(v)] && (head.P[size_t(v)].x > 0) == (side == 1)) { share[size_t(v)] = 1; ear.push_back(v); }
            if (ear.size() < 50 || rep.ears_mm[side] < 0) continue;
            for (auto& e : head.edges) for (int j = 0; j < 2; ++j) if (share[size_t(e[size_t(j)])] == 1 && share[size_t(e[size_t(1 - j)])] < 0.5) share[size_t(e[size_t(1 - j)])] = 0.5;
            int best = -1;
            double most = 0;
            for (size_t k = 0; k < cams.size(); ++k) {
                if (!good[k] || (yaw[k] > 0) != (side == 1) || std::fabs(yaw[k]) < 25) continue;
                double sum = 0;
                const V3 eye = cams[k].eye();
                for (int v : ear) {
                    int x, y;
                    if (sees(int(k), head.P[size_t(v)], normal[size_t(v)], x, y) <= 0) continue;
                    if (m.frames[k].mask[size_t(y) * size_t(m.hw) + size_t(x)] < 128) continue;
                    sum += std::max(0.0, dot(unit(eye - head.P[size_t(v)]), normal[size_t(v)]));
                }
                sum *= m.frames[k].sharpness;
                if (sum > most) { most = sum; best = int(k); }
            }
            if (best < 0) continue;
            const size_t k = size_t(best);
            const Camera& cam = cams[k];
            const V3 eye = cam.eye();
            draw_depth(head.P, skin_faces, cam, f / 2, (cx + 0.5) / 2 - 0.5, (cy + 0.5) / 2 - 0.5, m.hw, m.hh, own[k]);
            const vector<float> strands = wide_hair(k, 0.002);
            const double dark = 0.25 * (0.2126 * tex.skin_tone[0] + 0.7152 * tex.skin_tone[1] + 0.0722 * tex.skin_tone[2]);
            // Seen by the frame: on the finished head, and on the picture's head. Returns the colour there.
            auto look = [&](V3 p, V3 n, double least, V3& colour) {
                const V3 q = cam.to(p);
                const double u = f * q.x / q.z + cx, v = f * q.y / q.z + cy;
                if (u < 4 || v < 4 || u > m.width - 5 || v > m.height - 5) return false;
                const size_t at = size_t(std::min(int(v / 2 + 0.25), m.hh - 1)) * size_t(m.hw) + size_t(std::min(int(u / 2 + 0.25), m.hw - 1));
                if (m.frames[k].mask[at] < 128 || strands[at] > 0.5f || !(own[k][at] > 0) || q.z > own[k][at] + 0.0025) return false;
                if (dot(unit(eye - p), n) < least) return false;
                colour = m.frames[k].colour(u, v);
                return 0.2126 * colour.x + 0.7152 * colour.y + 0.0722 * colour.z > dark;      // darker: hair behind the ear
            };
            // Beside the ear, on skin the frames reached: how the texture's colours stand to this frame's.
            V3 centre;
            for (int v : ear) centre = centre + head.P[size_t(v)];
            centre = centre * (1.0 / double(ear.size()));
            vector<double> ratio[3];
            for (int y = 2; y < size; y += 5) for (int x = 2; x < size; x += 5) {
                const size_t at = size_t(y) * size_t(size) + size_t(x);
                if (on.tri[at] < 0 || tex.reached[at] < 230) continue;
                const V3 p = mixed(on, at, head.P);
                if (length(p - centre) > 0.075) continue;
                V3 c;
                if (!look(p, unit(mixed(on, at, normal)), 0.5, c) || std::min({c.x, c.y, c.z}) < 20) continue;
                ratio[0].push_back(tex.rgb[3 * at] / c.x); ratio[1].push_back(tex.rgb[3 * at + 1] / c.y); ratio[2].push_back(tex.rgb[3 * at + 2] / c.z);
            }
            double gain[3] = {1, 1, 1};
            if (ratio[0].size() > 60) for (int c = 0; c < 3; ++c) gain[c] = std::min(std::max(middle_of(ratio[c]), 0.6), 1.7);

            int x0 = size, x1 = -1, y0 = size, y1 = -1;
            for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
                const size_t at = size_t(y) * size_t(size) + size_t(x);
                if (on.tri[at] >= 0 && mixed(on, at, share) > 0.01) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
            }
            if (x1 < x0) continue;
            const int w = x1 - x0 + 1, h = y1 - y0 + 1;
            vector<float> colour(size_t(w) * size_t(h) * 3, 0), amount(size_t(w) * size_t(h), 0), seen(size_t(w) * size_t(h), 0);
            side_by_side(h, threads, [&](int r0, int r1) {
                for (int r = r0; r < r1; ++r) for (int c = 0; c < w; ++c) {
                    const size_t at = size_t(r + y0) * size_t(size) + size_t(c + x0), i = size_t(r) * size_t(w) + size_t(c);
                    if (on.tri[at] < 0) continue;
                    const double s = mixed(on, at, share);
                    if (s <= 0.01) continue;
                    amount[i] = float(ramp(s));
                    V3 got;
                    const V3 p = mixed(on, at, head.P), n = unit(mixed(on, at, normal));
                    if (!look(p, n, 0.12, got)) continue;
                    seen[i] = float(ramp((dot(unit(eye - p), n) - 0.12) / 0.2) + 0.02);
                    colour[3 * i] = float(got.x * gain[0]); colour[3 * i + 1] = float(got.y * gain[1]); colour[3 * i + 2] = float(got.z * gain[2]);
                }
            });
            // What it does not see: the colours beside it, carried in ever wider rounds (a pyramid of sums).
            vector<vector<float>> sums = {vector<float>(colour.size())}, weights = {seen};
            for (size_t i = 0; i < seen.size(); ++i) for (size_t c = 0; c < 3; ++c) sums[0][3 * i + c] = colour[3 * i + c] * seen[i];
            vector<std::array<int, 2>> dims = {{w, h}};
            while (dims.back()[0] > 2 || dims.back()[1] > 2) {
                const int pw = dims.back()[0], ph = dims.back()[1], qw = (pw + 1) / 2, qh = (ph + 1) / 2;
                vector<float> s(size_t(qw) * size_t(qh) * 3, 0), g(size_t(qw) * size_t(qh), 0);
                for (int y = 0; y < ph; ++y) for (int x = 0; x < pw; ++x) {
                    const size_t from = size_t(y) * size_t(pw) + size_t(x), to = size_t(y / 2) * size_t(qw) + size_t(x / 2);
                    g[to] += weights.back()[from];
                    for (size_t c = 0; c < 3; ++c) s[3 * to + c] += sums.back()[3 * from + c];
                }
                sums.push_back(s); weights.push_back(g); dims.push_back({qw, qh});
            }
            side_by_side(h, threads, [&](int r0, int r1) {
                for (int r = r0; r < r1; ++r) for (int c = 0; c < w; ++c) {
                    const size_t i = size_t(r) * size_t(w) + size_t(c);
                    if (amount[i] <= 0) continue;
                    double got[3] = {0, 0, 0}, left = 1;
                    for (size_t level = 0; level < sums.size() && left > 0.01; ++level) {
                        const size_t at = size_t(r >> level) * size_t(dims[level][0]) + size_t(c >> level);
                        const double g = weights[level][at];
                        if (g <= 1e-6) continue;
                        const double use = left * (level == 0 ? std::min(g, 1.0) : 1.0 - std::exp(-g));
                        for (size_t q = 0; q < 3; ++q) got[q] += use * sums[level][3 * at + q] / g;
                        left -= use;
                    }
                    if (left > 0.5) continue;
                    unsigned char* to = tex.rgb + 3 * (size_t(r + y0) * size_t(size) + size_t(c + x0));
                    for (size_t q = 0; q < 3; ++q) to[q] = (unsigned char)std::lround(std::min(std::max(to[q] * (1 - amount[i]) + amount[i] * got[q] / (1 - left), 0.0), 255.0));
                    unsigned char& reached = tex.reached[size_t(r + y0) * size_t(size) + size_t(c + x0)];
                    reached = std::max(reached, (unsigned char)std::lround(255 * amount[i]));       // no grain of the forehead over it
                }
            });
        }
    }
};

} // namespace

int avc_maker_make(avc_maker* maker, const avc_template* tpl, const char* static_dir, const char* out_dir, const avc_make_options* options,
                   float* points, avc_make_report* report, char* error, size_t error_size) {
    avc_make_report rep = {};
    try {
        if (!maker || !tpl || !static_dir || !out_dir) throw std::runtime_error("nothing to make an avatar from");
        if (maker->frames.size() < 8) throw std::runtime_error("too few frames");
        std::stable_sort(maker->frames.begin(), maker->frames.end(), [](const Frame& a, const Frame& b) { return a.seconds < b.seconds; });
        const avc_make_options opt = options ? *options : avc_make_default_options();
        Making make(*maker, tpl, opt, rep);
        double began = now();
        auto step = [&](int k, const std::function<void()>& work) {
            if (opt.progress) opt.progress(opt.user, k);
            work();
            const double t = now();
            rep.seconds[k] = t - began;
            began = t;
        };
        step(AVC_MAKE_CAMERAS, [&] { make.find_cameras(); });
        step(AVC_MAKE_SURFACE, [&] { make.measure_surface(); });
        step(AVC_MAKE_SHAPE, [&] { make.fit(); make.fit_ears(); make.reshape(); make.smooth_neck(); make.fit_under_chin(); make.measure_face(); });
        step(AVC_MAKE_SKIN, [&] { make.paint(static_dir, out_dir); make.rest(static_dir, out_dir); });
        if (opt.hair) step(AVC_MAKE_HAIR, [&] { make.dress(out_dir); });
        if (points) for (int i = 0; i < make.head.N; ++i) { points[3 * i] = float(make.head.P[size_t(i)].x); points[3 * i + 1] = float(make.head.P[size_t(i)].y); points[3 * i + 2] = float(make.head.P[size_t(i)].z); }
        if (report) *report = rep;
        return 0;
    } catch (...) {
        const avc::Caught e;
        if (report) *report = rep;
        if (error && error_size) std::snprintf(error, error_size, "%s", e.what());
        return 1;
    }
}
