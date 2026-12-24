#include "avatar_core_film.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "avatar_core_quality.h"

// The limits below were set on five videos filmed by hand (IMG_1183, 1217, 1220, 1221, 1222; README, "Videoyla çekim"): a head
// held straight reads 0 to 11 degrees of pitch below nought, the landmarks are found up to 50 to 65 degrees of turn, the
// head turns at 10 degrees a second mostly and 25 to 45 at most, the face takes 0.25 to 0.6 of the picture's height.
namespace {

const int MIDDLE = AVC_FILM_TURNS / 2;
const float DEGREES = 57.29578f;

const float FRONT_TURN = 10;            // straight ahead: at most this far to either side
const double FRONT_SECONDS = 1.2;       // held straight ahead
const float TOO_FAST = 50;              // degrees a second; faster is blurred
const float SIDE_REACHED = 40;          // a side is filmed when the head has been turned this far...
const float SIDE_LOST = 36;             // ...or this far and then out of the landmarks' sight
const double LOST_SECONDS = 0.25;
const float SIDE_SHARE = 0.83f;         // ...and this share of the turns on the way was slow enough
const float BELOW_LEAST = 18, BELOW_MOST = 42;      // the camera this much lower than at the front (beyond it the neck bends)
const double BELOW_SECONDS = 1.0;
const float TOP_BENT = 22;              // the head bent this much from where it was at the front; soon after, the face is lost
const float TOP_LOST = 10;              // a face lost when it was bent this far already is lost to the bending
const double TOP_SECONDS = 4.5;         // (avc_film_choose_top wants at least three, and a dozen frames of them)
const float TEETH_GAP = 0.15f;          // the lips' gap tools/teeth_from_video.py asks for
const double TEETH_SECONDS = 1.8;
const double SKIP_SECONDS = 12;
const double SAY_SECONDS = 0.35;        // an advice has to hold this long before it takes another's place on the screen

float clamp01(double v) { return float(std::min(std::max(v, 0.0), 1.0)); }

} // namespace

int avc_read_face(const float* p, const float* pose, int width, int height, avc_face_reading* out) {
    if (!p || !out || width < 1 || height < 1) return 0;
    auto x = [&](int i) { return p[3 * i] * width; };
    auto y = [&](int i) { return p[3 * i + 1] * height; };
    auto z = [&](int i) { return p[3 * i + 2] * width; };
    float left = p[0], right = left, top = p[1], bottom = top;
    for (int i = 0; i < 468; ++i) {
        left = std::min(left, p[3 * i]); right = std::max(right, p[3 * i]);
        top = std::min(top, p[3 * i + 1]); bottom = std::max(bottom, p[3 * i + 1]);
    }
    if (!(bottom > top) || !(right > left) || !std::isfinite(left + right + top + bottom)) return 0;
    if (pose) {         // the face's forward axis (the matrix's third column) in the picture's axes: x right, y up, z to the camera
        out->yaw = std::atan2(pose[8], pose[10]) * DEGREES;
        out->pitch = std::atan2(pose[9], std::hypot(pose[8], pose[10])) * DEGREES;
    } else {
        out->yaw = std::atan2(z(263) - z(33), x(263) - x(33)) * DEGREES;
        out->pitch = std::atan2(z(10) - z(152), y(152) - y(10)) * DEGREES;
    }
    out->roll = std::atan2(y(263) - y(33), std::hypot(x(263) - x(33), z(263) - z(33))) * DEGREES;
    out->height = bottom - top;
    out->center_x = (left + right) / 2;
    out->center_y = (top + bottom) / 2;
    // The pupils' distance with its depth: it does not narrow as the head turns.
    float pupils = std::sqrt(std::pow(x(468) - x(473), 2.0f) + std::pow(y(468) - y(473), 2.0f) + std::pow(z(263) - z(33), 2.0f) * 0.5f);
    out->lips = pupils > 0 ? std::hypot(x(13) - x(14), y(13) - y(14)) / pupils : 0;
    return 1;
}

struct avc_filming {
    bool filming = false;
    double began = 0, part_began = 0;       // on the caller's clock
    double last = -1, last_face = -1;
    bool had = false;                       // `before` holds the last picture's reading (it showed a face)
    avc_face_reading before = {};
    int part = AVC_FILM_FRONT, advice = AVC_ADVICE_NO_FACE, side = 0;
    int said = AVC_ADVICE_NO_FACE, said_part = AVC_FILM_FRONT;      // what the screen shows: `advice` when it has held for a while
    double unsaid = -1;                     // since when they differ
    bool ready = false;
    bool gone_bent = false;                 // the last face seen was that of a head being bent down
    double held = 0;                        // how long the present part's pose has been held, in all
    double yaws = 0, pitches = 0;           // sums over the front's readings
    int fronts = 0;
    float front_yaw = 0, front_pitch = -8;
    float turn = 0, progress = 0;
    bool reached[2] = {false, false};       // the end of the left and the right side was seen
    unsigned char turned[AVC_FILM_TURNS] = {};
    double from[AVC_FILM_PARTS], to[AVC_FILM_PARTS];

    avc_filming() { std::fill(from, from + AVC_FILM_PARTS, -1.0); std::fill(to, to + AVC_FILM_PARTS, -1.0); }

    static float step() { return AVC_FILM_REACH / MIDDLE; }

    void next(double now, bool filmed) {
        if (filmed) { from[part] = part_began - began; to[part] = now - began; }
        ++part;
        part_began = now;
        held = 0;
        progress = 0;
    }

    // Marks the turns from one reading's to the next one's.
    void mark(float a, float b) {
        if (a > b) std::swap(a, b);
        for (int k = 0; k < AVC_FILM_TURNS; ++k) {
            float at = (k - MIDDLE) * step();
            if (at >= a - step() / 2 && at <= b + step() / 2) turned[k] = 1;
        }
    }

    float share(int sign) const {
        int seen = 0;
        for (int k = 1; k <= MIDDLE; ++k) seen += turned[MIDDLE + sign * k];
        return float(seen) / MIDDLE;
    }

    // Where the face is in the picture; KEEP when that is right.
    static int placed(const avc_face_reading& r, float turn, bool front) {
        if (r.height < 0.22f) return AVC_ADVICE_CLOSER;
        if (r.height > 0.66f) return AVC_ADVICE_FARTHER;
        float room = front ? 0.28f : 0.28f - 0.16f * clamp01(std::fabs(turn) / 45);       // a turned face lies to the side of the head
        if (r.center_x < room || r.center_x > 1 - room || r.center_y < 0.25f || r.center_y > 0.78f) return AVC_ADVICE_CENTRE;
        if (std::fabs(r.roll) > (front ? 16 : 28)) return AVC_ADVICE_UPRIGHT;
        return AVC_ADVICE_KEEP;
    }

    static int straight(const avc_face_reading& r) {
        int where = placed(r, 0, true);
        if (where != AVC_ADVICE_KEEP) return where;
        if (std::fabs(r.yaw) > FRONT_TURN) return AVC_ADVICE_STRAIGHT;
        if (r.pitch > 14) return AVC_ADVICE_RAISE;
        if (r.pitch < -26) return AVC_ADVICE_STRAIGHT;
        if (r.lips > 0.12f) return AVC_ADVICE_MOUTH_SHUT;
        return AVC_ADVICE_KEEP;
    }

    void look(double now, const avc_face_reading* r) {
        const double dt = last < 0 ? 0 : std::min(std::max(now - last, 0.0), 0.4);
        last = now;
        const bool was = had;
        const avc_face_reading old = before;
        had = r != nullptr;
        if (r) { before = *r; }

        if (!filming) {
            advice = r ? straight(*r) : AVC_ADVICE_NO_FACE;
            ready = advice == AVC_ADVICE_KEEP;
            turn = 0;
            return;
        }
        if (part >= AVC_FILM_DONE) return;

        if (!r && part == AVC_FILM_TOP && gone_bent) {
            bent(now, dt);
            return;
        }
        if (!r) {
            // A side ends where the landmarks lose the face: turned far enough, that is the end of it.
            if ((part == AVC_FILM_SIDE || part == AVC_FILM_OTHER_SIDE) && side && last_face >= 0 && now - last_face >= LOST_SECONDS) {
                int sign = part == AVC_FILM_SIDE ? side : -side;
                if (turn * sign >= SIDE_LOST) {
                    mark(turn, sign * AVC_FILM_REACH);
                    end_of_side(now, sign);
                    return;
                }
            }
            advice = AVC_ADVICE_NO_FACE;
            return;
        }
        last_face = now;
        turn = r->yaw - front_yaw;
        const float speed = was && dt > 0 ? std::fabs(r->yaw - old.yaw) / float(dt) : 0;
        const float lower = r->pitch - front_pitch;
        gone_bent = lower < -TOP_LOST && std::fabs(turn) < 40;

        switch (part) {
        case AVC_FILM_FRONT:
            advice = straight(*r);
            if (advice != AVC_ADVICE_KEEP) break;
            if (speed > 25) { advice = AVC_ADVICE_STILL; break; }
            held += dt;
            yaws += r->yaw; pitches += r->pitch; ++fronts;
            progress = clamp01(held / FRONT_SECONDS);
            if (held >= FRONT_SECONDS) {
                front_yaw = float(yaws / fronts);
                front_pitch = float(pitches / fronts);
                mark(0, r->yaw - front_yaw);            // on from the middle to where the head is now
                next(now, true);
                advice = AVC_ADVICE_TURN;
            }
            break;

        case AVC_FILM_SIDE:
        case AVC_FILM_OTHER_SIDE: {
            int where = placed(*r, turn, false);
            if (where != AVC_ADVICE_KEEP) { advice = where; break; }
            if (part == AVC_FILM_SIDE && !side && std::fabs(turn) > 15) side = turn > 0 ? 1 : -1;
            const bool fast = speed > TOO_FAST;
            // The same slow turn is worth marking on whichever side it is, and on the way back as well.
            if (!fast && was) mark(old.yaw - front_yaw, turn);
            if (part == AVC_FILM_SIDE && !side) { advice = fast ? AVC_ADVICE_SLOWER : AVC_ADVICE_TURN; break; }
            int sign = part == AVC_FILM_SIDE ? side : -side;
            if (turn * sign >= SIDE_REACHED) reached[sign > 0] = true;
            progress = share(sign) * 0.98f;
            if (reached[sign > 0] && share(sign) >= SIDE_SHARE) { end_of_side(now, sign); break; }
            advice = fast || reached[sign > 0] ? AVC_ADVICE_SLOWER : turn * sign < 12 && part == AVC_FILM_OTHER_SIDE ? AVC_ADVICE_OTHER_WAY : AVC_ADVICE_TURN_ON;
            break;
        }

        case AVC_FILM_BELOW:
            if (std::fabs(turn) > 20) { advice = AVC_ADVICE_FACE_CAMERA; break; }
            if (lower > BELOW_MOST) { advice = AVC_ADVICE_LOWER_LESS; break; }
            if (lower < BELOW_LEAST) {
                advice = AVC_ADVICE_LOWER;
                progress = std::max(progress, 0.5f * clamp01(lower / BELOW_LEAST));
                break;
            }
            advice = AVC_ADVICE_KEEP;
            held += dt;
            progress = 0.5f + 0.5f * clamp01(held / BELOW_SECONDS);
            if (held >= BELOW_SECONDS) { next(now, true); advice = AVC_ADVICE_RAISE; }
            break;

        case AVC_FILM_TOP:
            if (lower < -TOP_BENT) { bent(now, dt); break; }
            advice = lower > 14 ? AVC_ADVICE_RAISE : AVC_ADVICE_BEND;
            break;

        case AVC_FILM_TEETH:
            if (std::fabs(turn) > 13) { advice = AVC_ADVICE_FACE_CAMERA; break; }
            if (lower > 14) { advice = AVC_ADVICE_RAISE; break; }
            if (r->lips < TEETH_GAP) { advice = AVC_ADVICE_TEETH; break; }
            advice = AVC_ADVICE_KEEP;
            held += dt;
            progress = clamp01(held / TEETH_SECONDS);
            if (held >= TEETH_SECONDS) next(now, true);
            break;
        }
    }

    // The top of the head is in the picture: mostly without a face to be found.
    void bent(double now, double dt) {
        advice = AVC_ADVICE_BENT;
        held += dt;
        progress = clamp01(held / TOP_SECONDS);
        if (held >= TOP_SECONDS) next(now, true);
    }

    // Readings waver about a limit; the words on the screen must not.
    void say(double now) {
        if (advice == said || part != said_part) { said = advice; said_part = part; unsaid = -1; return; }
        if (unsaid < 0) unsaid = now;
        if (now - unsaid >= SAY_SECONDS) { said = advice; unsaid = -1; }
    }

    void end_of_side(double now, int sign) {
        reached[sign > 0] = true;
        next(now, true);
        advice = part == AVC_FILM_OTHER_SIDE ? AVC_ADVICE_OTHER_WAY : AVC_ADVICE_FACE_CAMERA;
    }
};

avc_filming* avc_filming_create(void) { return new avc_filming(); }
void avc_filming_free(avc_filming* f) { delete f; }

void avc_filming_reset(avc_filming* f) { *f = avc_filming(); }

void avc_filming_start(avc_filming* f, double now) {
    *f = avc_filming();
    f->filming = true;
    f->began = f->part_began = now;
    f->advice = f->said = AVC_ADVICE_KEEP;
}

void avc_filming_reading(avc_filming* f, double now, const avc_face_reading* reading) {
    f->look(now, reading);
    f->say(now);
}

void avc_filming_skip(avc_filming* f, double now) {
    if (!f->filming || f->part >= AVC_FILM_DONE) return;
    if (f->part == AVC_FILM_SIDE && !f->side) f->side = 1;
    f->last = now;
    f->next(now, false);
}

void avc_filming_state(const avc_filming* f, avc_film_state* s) {
    s->part = f->part;
    s->advice = f->said;
    s->ready = f->ready && f->said == AVC_ADVICE_KEEP && !f->filming;
    s->progress = f->progress;
    s->turn = f->had ? f->turn : 0;
    s->side = f->side;
    s->may_skip = f->filming && f->part < AVC_FILM_DONE && f->last - f->part_began > SKIP_SECONDS;
    s->seconds = f->filming ? std::max(f->last - f->began, 0.0) : 0;
}

void avc_filming_turns(const avc_filming* f, unsigned char* turned) { std::copy(f->turned, f->turned + AVC_FILM_TURNS, turned); }

int avc_filming_part(const avc_filming* f, int part, double* from, double* to) {
    if (part < 0 || part >= AVC_FILM_PARTS || f->to[part] < 0) return 0;
    if (from) *from = f->from[part];
    if (to) *to = f->to[part];
    return 1;
}

const char* avc_film_title(int part) {
    switch (part) {
    case AVC_FILM_FRONT: return "Kameraya düz bakın";
    case AVC_FILM_SIDE: return "Başınızı yavaşça bir yana çevirin";
    case AVC_FILM_OTHER_SIDE: return "Şimdi yavaşça öbür yana";
    case AVC_FILM_BELOW: return "Telefonu yavaşça aşağı indirin";
    case AVC_FILM_TOP: return "Başınızı yavaşça öne eğin";
    case AVC_FILM_TEETH: return "Dişlerinizi göstererek gülümseyin";
    default: return "Çekim tamamlandı";
    }
}

const char* avc_film_words(int advice) {
    switch (advice) {
    case AVC_ADVICE_KEEP: return "Böyle kalın";
    case AVC_ADVICE_NO_FACE: return "Yüzünüzü dairenin içine getirin";
    case AVC_ADVICE_CLOSER: return "Biraz yaklaşın";
    case AVC_ADVICE_FARTHER: return "Biraz uzaklaşın";
    case AVC_ADVICE_CENTRE: return "Yüzünüzü ortalayın";
    case AVC_ADVICE_UPRIGHT: return "Başınızı dik tutun";
    case AVC_ADVICE_STRAIGHT: return "Yüzünüz tam karşıya dönük olsun";
    case AVC_ADVICE_STILL: return "Kıpırdamadan durun";
    case AVC_ADVICE_MOUTH_SHUT: return "Ağzınız kapalı, yüzünüz gevşek olsun";
    case AVC_ADVICE_TURN: return "Hangi yandan başlayacağınız fark etmez";
    case AVC_ADVICE_TURN_ON: return "Çevirmeye devam edin, kulağınız görünsün";
    case AVC_ADVICE_OTHER_WAY: return "Öbür kulağınız görünene kadar çevirin";
    case AVC_ADVICE_SLOWER: return "Daha yavaş; boş kalan çizgilerin üzerinden yeniden geçin";
    case AVC_ADVICE_FACE_CAMERA: return "Yüzünüzü yeniden kameraya çevirin";
    case AVC_ADVICE_LOWER: return "Başınız dik kalsın, çenenizin altı görünsün";
    case AVC_ADVICE_LOWER_LESS: return "Biraz yukarı kaldırın";
    case AVC_ADVICE_RAISE: return "Telefonu göz hizasına kaldırın";
    case AVC_ADVICE_TEETH: return "Dişleriniz birbirine değsin, dudaklarınız açılsın";
    case AVC_ADVICE_BEND: return "Telefon göz hizasında dursun, saçınızın tepesi görünsün";
    case AVC_ADVICE_BENT: return "Böyle kalın; sesi duyunca başınızı kaldırın";
    default: return "";
    }
}

// ---- choosing frames

int avc_film_steady(const avc_film_frame* frames, int count, int i) {
    if (i < 0 || i >= count || !frames[i].found) return 0;
    for (int way : {-1, 1}) {
        for (int k = i; k + way >= 0 && k + way < count && std::fabs(frames[k + way].seconds - frames[i].seconds) < 0.35; k += way) {
            const avc_film_frame &a = frames[k], &b = frames[k + way];
            const double dt = std::max(std::fabs(b.seconds - a.seconds), 0.03);
            if (!b.found || std::fabs(b.face.yaw - a.face.yaw) / dt > 70 || std::fabs(b.face.pitch - a.face.pitch) / dt > 70 || std::fabs(b.face.height - a.face.height) / dt > 0.5) return 0;
        }
    }
    return 1;
}

int avc_film_choose_view(const avc_film_frame* frames, int count, float turn, double moment, int most, int* chosen) {
    struct Scored { double score; int index; };
    std::vector<Scored> all;
    const bool front = std::fabs(turn) < 1;
    for (int pass = 0; pass < 2 && all.empty(); ++pass)
    for (int i = 0; i < count; ++i) {
        const avc_film_frame& f = frames[i];
        if (!f.found || (pass == 0 && !avc_film_steady(frames, count, i))) continue;
        const double off = f.face.yaw - turn;
        if (std::fabs(off) > (front ? 12 : 15)) continue;
        if (f.face.pitch < -26 || f.face.pitch > 14 || std::fabs(f.face.roll) > 30) continue;
        // Off the wanted turn by a few degrees costs little, by ten about as much as half the sharpness.
        const double late = moment < 0 ? 1 : 1 / (1 + std::fabs(f.seconds - moment) / 25);
        const double near = std::exp(-0.5 * std::pow(off / (front ? 6 : 9), 2)) * std::exp(-0.5 * std::pow((f.face.pitch + 6) / 14, 2));
        all.push_back({late * near * avc_quality_score(f.sharpness, f.eyes_open, f.mouth_open), i});
    }
    std::stable_sort(all.begin(), all.end(), [](const Scored& a, const Scored& b) { return a.score > b.score; });
    int n = 0;
    for (const Scored& s : all) {
        if (n >= most) break;
        bool apart = true;
        for (int k = 0; k < n; ++k) apart = apart && std::fabs(frames[chosen[k]].seconds - frames[s.index].seconds) >= 0.25;
        if (apart) chosen[n++] = s.index;
    }
    return n;
}

int avc_film_choose_spread(const avc_film_frame* frames, int count, int most, int* chosen) {
    struct Way { double x, y, z; int index; };
    std::vector<Way> ways;
    for (int i = 0; i < count; ++i) {
        const avc_film_frame& f = frames[i];
        // Beyond these the neck bends under the head and the landmarks lie worse: such frames led the search astray.
        if (!f.found || f.face.pitch < -34 || f.face.pitch > 28 || std::fabs(f.face.yaw) > 55) continue;
        const double yaw = f.face.yaw / DEGREES, pitch = f.face.pitch / DEGREES;
        ways.push_back({std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch), i});
    }
    if (ways.empty() || most < 1) return 0;
    std::vector<double> gap(ways.size(), 1e9);
    std::vector<int> picked;
    size_t at = 0;
    for (size_t i = 1; i < ways.size(); ++i) if (ways[i].z > ways[at].z) at = i;           // the most frontal first
    while (int(picked.size()) < std::min(most, int(ways.size()))) {
        picked.push_back(ways[at].index);
        gap[at] = 0;
        size_t far = at;
        for (size_t i = 0; i < ways.size(); ++i) {
            const double d = std::hypot(ways[i].x - ways[at].x, ways[i].y - ways[at].y, ways[i].z - ways[at].z);
            gap[i] = std::min(gap[i], d);
            if (gap[i] > gap[far]) far = i;
        }
        if (gap[far] <= 0) break;
        at = far;
    }
    std::sort(picked.begin(), picked.end());
    std::copy(picked.begin(), picked.end(), chosen);
    return int(picked.size());
}

int avc_film_choose_round(const avc_film_frame* frames, int count, int most, int* chosen) {
    struct Way { double x, y, z; int index; double score; };
    std::map<std::pair<int, int>, Way> cells;           // of every direction, about four degrees wide, the best frame
    for (int i = 0; i < count; ++i) {
        const avc_film_frame& f = frames[i];
        if (!f.found || f.mouth_open > 0.2f || f.face.pitch < -45 || f.face.pitch > 38 || !avc_film_steady(frames, count, i)) continue;
        const double score = avc_quality_score(f.sharpness, f.eyes_open, f.mouth_open), yaw = f.face.yaw / DEGREES, pitch = f.face.pitch / DEGREES;
        const std::pair<int, int> cell(int(std::lround(f.face.yaw / 4)), int(std::lround(f.face.pitch / 5)));
        auto at = cells.find(cell);
        if (at == cells.end() || score > at->second.score) cells[cell] = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch), i, score};
    }
    if (cells.empty() || most < 1) return 0;
    std::vector<int> picked;
    std::vector<Way> ways;
    for (auto& c : cells) ways.push_back(c.second);
    std::vector<double> gap(ways.size(), 1e9);
    auto take = [&](int index) {
        picked.push_back(index);
        const double yaw = frames[index].face.yaw / DEGREES, pitch = frames[index].face.pitch / DEGREES;
        const double x = std::sin(yaw) * std::cos(pitch), y = std::sin(pitch), z = std::cos(yaw) * std::cos(pitch);
        for (size_t i = 0; i < ways.size(); ++i) gap[i] = ways[i].index == index ? 0 : std::min(gap[i], std::hypot(ways[i].x - x, ways[i].y - y, ways[i].z - z));
    };
    double front = -1;
    for (float turn : {0.0f, 35.0f, -35.0f}) {
        int best = 0;
        if (int(picked.size()) >= most || avc_film_choose_view(frames, count, turn, front, 1, &best) < 1) continue;
        if (turn == 0) front = frames[best].seconds;
        if (std::find(picked.begin(), picked.end(), best) == picked.end()) take(best);
    }
    while (int(picked.size()) < most) {
        const size_t far = size_t(std::max_element(gap.begin(), gap.end()) - gap.begin());
        if (gap[far] <= 0.02) break;                    // about a degree: nothing new
        take(ways[far].index);
    }
    std::sort(picked.begin(), picked.end());
    std::copy(picked.begin(), picked.end(), chosen);
    return int(picked.size());
}

enum { SHOWN, BENT, AWAY };             // the face is there; the head is bent down; no face, and the head is turned away
static std::vector<char> kinds_of(const avc_film_frame* given, int count) {
    // A face that is there for less than half a second between two stretches without one is none: curls or a collar at the back of the head.
    std::vector<avc_film_frame> frames(given, given + count);
    for (int i = 0; i < count;) {
        if (!given[i].found) { ++i; continue; }
        int end = i;
        while (end < count && given[end].found) ++end;
        if (i > 0 && end < count && given[end - 1].seconds - given[i].seconds < 0.45) for (int k = i; k < end; ++k) frames[size_t(k)].found = 0;
        i = end;
    }
    // How the person holds the head when looking ahead: the middle of the first three seconds that show it so. (tools/head_bends.py)
    std::vector<float> ahead;
    double since = 0;
    for (int i = 0; i < count; ++i) if (frames[size_t(i)].found && std::fabs(frames[size_t(i)].face.yaw) < 12) {
        if (ahead.empty()) since = frames[size_t(i)].seconds;
        if (frames[size_t(i)].seconds > since + 3) break;
        ahead.push_back(frames[size_t(i)].face.pitch);
    }
    float rest = -8;
    if (ahead.size() >= 5) { std::nth_element(ahead.begin(), ahead.begin() + long(ahead.size() / 2), ahead.end()); rest = ahead[ahead.size() / 2]; }
    const float DOWN = std::min(std::max(rest - 10, -30.0f), -18.0f);
    const double BESIDE = 1.5;
    auto down = [&](int i) { return frames[size_t(i)].face.pitch < DOWN; };
    // Whether the faces beside a stretch without one lead to a bent head: they look down, or ahead without the chin raised.
    auto leads_down = [&](int from, int way) {
        int first = -1;
        bool any = false;
        for (int i = from; i >= 0 && i < count && std::fabs(frames[size_t(i)].seconds - frames[size_t(from)].seconds) < BESIDE; i += way) {
            if (!frames[size_t(i)].found) continue;
            if (first < 0) first = i;
            any = any || down(i);
        }
        if (first < 0) return false;
        const float yaw = std::fabs(frames[size_t(first)].face.yaw);
        return (any && yaw < 50) || (yaw < 30 && frames[size_t(first)].face.pitch < rest + 8);
    };
    std::vector<char> kind(size_t(count), SHOWN);
    for (int i = 0; i < count;) {
        if (frames[size_t(i)].found) { kind[size_t(i)] = down(i) ? BENT : SHOWN; ++i; continue; }
        int end = i;
        while (end < count && !frames[size_t(end)].found) ++end;
        if (end - i >= 5) std::fill(kind.begin() + i, kind.begin() + end, char(leads_down(i - 1, -1) || leads_down(end, 1) ? BENT : AWAY));      // (a few lost frames are only that)
        i = end;
    }
    return kind;
}

int avc_film_choose_top(const avc_film_frame* frames, int count, const int* taken, int taken_count, int most, int* chosen) {
    if (count < 1 || most < 1) return 0;
    const double PAD = 0.5;
    const std::vector<char> kind = kinds_of(frames, count);
    // The stretches of a kind. A nod is no bend; one who turns the head between two bends has not lifted it.
    using Runs = std::vector<std::pair<double, double>>;
    auto runs_of = [&](int which, double pad, double bridge, double least) {
        Runs runs;
        for (int i = 0; i < count; ++i) if (kind[size_t(i)] == which) {
            const double a = std::max(frames[i].seconds - pad, frames[0].seconds), b = std::min(frames[i].seconds + pad, frames[count - 1].seconds);
            if (!runs.empty() && a <= runs.back().second + bridge) runs.back().second = b; else runs.push_back({a, b});
        }
        runs.erase(std::remove_if(runs.begin(), runs.end(), [&](const std::pair<double, double>& r) { return r.second - r.first < least; }), runs.end());
        return runs;
    };
    auto length = [](const Runs& runs) { double all = 0; for (auto& r : runs) all += r.second - r.first; return all; };
    Runs bent = runs_of(BENT, PAD, 5, 2), away = runs_of(AWAY, 0, 0.25, 0.5);
    if (length(bent) < 3) bent.clear();
    auto inside = [](const Runs& runs, double t) { return std::any_of(runs.begin(), runs.end(), [&](const std::pair<double, double>& r) { return t >= r.first && t <= r.second; }); };
    // Where the head is turned away the camera goes on round it: a frame every ten degrees or so, but at least a third for the top.
    const double seconds_away = length(away), seconds_bent = length(bent);
    const int for_away = std::min(seconds_bent > 0 ? most * 2 / 3 : most, int(seconds_away / 0.5));
    const double step_bent = std::max(0.35, seconds_bent / std::max(most - for_away, 1)), step_away = std::max(0.5, seconds_away / std::max(for_away, 1));
    int n = 0;
    double last = -1e9;
    for (int i = 0; i < count && n < most; ++i) {
        const double t = frames[i].seconds;
        const bool is_bent = inside(bent, t), is_away = !is_bent && inside(away, t);
        if ((!is_bent && !is_away) || t < last + (is_bent ? step_bent : step_away) - 1e-6) continue;
        bool free = true;
        for (int k = 0; k < taken_count; ++k) free = free && std::fabs(frames[taken[k]].seconds - t) >= 0.15;
        if (!free) continue;
        chosen[n++] = i;
        last = t;
    }
    return n;
}

int avc_film_choose_links(const avc_film_frame* frames, int count, const int* taken, int taken_count, int most, int* chosen) {
    if (count < 1 || most < 1) return 0;
    const std::vector<char> kind = kinds_of(frames, count);
    const double ROUND = 2.0;           // the last faces before the head is turned away, too: there the chain begins
    std::vector<double> away, turns;
    for (int i = 0; i < count; ++i) {
        if (kind[size_t(i)] == AWAY) away.push_back(frames[i].seconds);
    }
    for (int i = 0; i < count;) {               // (where the face comes and goes within a second it is not being lost)
        if (kind[size_t(i)] != AWAY) { ++i; continue; }
        int end = i;
        while (end < count && kind[size_t(end)] == AWAY) ++end;
        if (frames[end - 1].seconds - frames[i].seconds > 1) for (int k : {i, end}) if (k > 0 && k < count) turns.push_back(frames[k].seconds);
        i = end;
    }
    auto beside = [](const std::vector<double>& of, double t, double by) { return std::any_of(of.begin(), of.end(), [&](double at) { return std::fabs(at - t) < by; }); };
    // Every fifth of a second, and every tenth where the face is just being lost: there the person still moves, and quickly.
    // When that is too many they are taken further apart, the still parts first: the chain has to come all the way round.
    std::vector<int> picked;
    for (int wider = 0; wider < 60; ++wider) {
        const double still = 0.2 + 0.1 * ((wider + 1) / 2), quick = 0.1 + 0.1 * (wider / 2);        // (the video is looked at ten times a second)
        picked.clear();
        double last = -1e9;
        for (int i = 0; i < count; ++i) {
            const double t = frames[i].seconds;
            bool free = true;
            for (int k = 0; k < taken_count; ++k) {
                const double at = frames[taken[k]].seconds;
                if (at <= t) last = std::max(last, at);
                free = free && std::fabs(at - t) >= 0.08;
            }
            if (!free || !beside(away, t, ROUND) || t < last + (beside(turns, t, 1.5) ? quick : still) - 0.01) continue;
            picked.push_back(i);
            last = t;
        }
        if (int(picked.size()) <= most) break;
    }
    const int n = std::min(int(picked.size()), most);
    std::copy(picked.begin(), picked.begin() + n, chosen);
    return n;
}

static int evenly(const std::vector<int>& of, int most, int* chosen) {
    const int n = std::min(std::max(most, 0), int(of.size()));
    for (int k = 0; k < n; ++k) chosen[k] = of[size_t(k) * of.size() / size_t(n)];
    return n;
}

int avc_film_choose_ahead(const avc_film_frame* frames, int count, int most, int* chosen) {
    std::vector<int> ahead;
    for (int i = 0; i < count; ++i)
        if (frames[i].found && std::fabs(frames[i].face.yaw) < 13 && std::fabs(frames[i].face.pitch + 4) < 11 && frames[i].face.lips < TEETH_GAP && frames[i].eyes_open > 0.15f && avc_film_steady(frames, count, i)) ahead.push_back(i);
    return evenly(ahead, most, chosen);
}

int avc_film_choose_teeth(const avc_film_frame* frames, int count, int most, int* chosen) {
    std::vector<int> bare;
    for (int i = 0; i < count; ++i) if (frames[i].found && frames[i].face.lips >= TEETH_GAP && std::fabs(frames[i].face.yaw) < 16 && std::fabs(frames[i].face.pitch) < 25) bare.push_back(i);
    return evenly(bare, most, chosen);
}

float avc_film_sharpness(const unsigned char* pixels, int width, int height, int channels, int row_bytes) {
    // The mean step between neighbours two pixels apart, over the picture's middle: motion takes it away.
    if (!pixels || width < 16 || height < 16 || channels < 1) return 0;
    double sum = 0;
    size_t n = 0;
    const int green = channels > 1 ? 1 : 0;
    for (int y = height / 8; y < height * 7 / 8; y += 3) {
        const unsigned char* row = pixels + size_t(y) * size_t(row_bytes);
        for (int x = width / 8; x < width * 7 / 8; x += 3) {
            const int here = row[x * channels + green];
            sum += std::abs(here - row[(x + 2) * channels + green]) + std::abs(here - (row + 2 * row_bytes)[x * channels + green]);
            ++n;
        }
    }
    return float(sum / double(std::max<size_t>(n, 1)));
}
