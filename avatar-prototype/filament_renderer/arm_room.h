// The arms kept out of the body (README, "Hareketler"): whatever a movement, a weight set by hand or the way he stands asks for,
// a hand and a forearm go no further in than the clothes on the trunk and the thighs, but are held off them, as a person's are by
// the thigh they rest on. Before this the hands hung 4 cm deep in the trousers, even with him standing still. Only the
// arithmetic; body_motion.h uses it.
#pragma once

#include "body.h"

namespace avatar {

class ArmRoom {
    using float3 = Body::float3;

public:
    explicit ArmRoom(const Body& b) : body(b) {
        auto index = [&](const std::string& name) { for (size_t i = 0; i < b.bones.size(); i++) if (b.bones[i].name == name) return i; return (size_t) 0; };
        const char* limb[] = {"Forearm", "Hand", "Palm", "Finger"};
        std::vector<int> kind(b.bones.size(), 0);                        // 1, 2: an arm below the elbow; 3: its upper part
        for (size_t i = 0; i < b.bones.size(); i++) {
            const std::string& s = b.bones[i].name;
            for (const char* w : limb) if (s.compare(1, std::strlen(w), w) == 0) kind[i] = s[0] == 'L' ? 1 : 2;
            if (s.compare(1, 8, "UpperArm") == 0) kind[i] = 3;
        }
        const size_t cloth = b.shapes.empty() ? 0 : b.foldPoints;
        const float top = b.bones[index("Spine2")].joint.y + 0.02f, knee = b.bones[index("LCalf")].joint.y + 0.05f, waist = b.under[0] < b.points.size() && cloth ? lowest(b, 0, b.under[0]) : 0;
        const float middle = b.bones[index("Spine")].joint.z, thigh = std::fabs(b.bones[index("LThigh")].joint.x);
        std::vector<float3> taken;
        for (size_t v = 0; v < b.points.size(); v++) {
            float of[4] = {0, 0, 0, 0};
            for (size_t c = 0; c < 4; c++) of[kind[b.boneOf[4 * v + c]]] += b.weightOf[4 * v + c];
            const float3 p = b.points[v];
            if (v < cloth) {                                             // the clothes the arms hang beside, their outside only
                const bool shirt = v < b.under[0];
                if (of[1] + of[2] + of[3] > 0.2f || (shirt ? p.y > top : p.y < knee || p.y > waist + 0.01f)) continue;
                const float3 from = shirt ? float3{0, 0, middle} : float3{p.x > 0 ? thigh : -thigh, 0, middle};
                if ((p.x - from.x) * b.normals[v].x + (p.z - from.z) * b.normals[v].z < 0) continue;
                if (near(taken, p, 0.030f)) continue;
                taken.push_back(p);
                cover.push_back(point(v));
            }
        }
        for (int side = 0; side < 2; side++) {
            std::vector<float3> on;
            for (size_t v = cloth; v < b.points.size(); v++) {
                float w = 0;
                for (size_t c = 0; c < 4; c++) if (kind[b.boneOf[4 * v + c]] == side + 1) w += b.weightOf[4 * v + c];
                if (w < 0.95f || near(on, b.points[v], 0.020f)) continue;
                on.push_back(b.points[v]);
                arm[side].push_back(point(v));
            }
            for (int k = 0; k < 2; k++) moves[side][k] = control(std::string(k ? "armForward" : "armOut") + (side ? "Right" : "Left"));
        }
        for (int k = 0; k < 2; k++) for (const Body::Turn& t : b.turns) if (t.control == moves[0][k] && b.bones[(size_t) t.bone].name == "LUpperArm") { plus[k] = t.plus; minus[k] = -t.minus; }
    }

    // The weights with the arms held off. seconds: since the last picture; far: put there (nothing eased).
    void hold(std::vector<float>& weights, float seconds, bool far) {
        if (cover.empty()) return;
        // How much each arm has to give, from what it gave last (a few rounds; it changes little from picture to picture).
        float want[2][2];
        for (int s = 0; s < 2; s++) for (int k = 0; k < 2; k++) want[s][k] = far ? 0 : asks[s][k];
        std::vector<float3> P(cover.size()), N(cover.size());
        {
            const auto placed = body.pose(weights);
            for (size_t i = 0; i < cover.size(); i++) { P[i] = at(cover[i], placed); N[i] = facing(cover[i], placed); }
        }
        std::vector<uint32_t> close[2];                                  // the clothes near each arm
        bool settled[2] = {false, false};
        for (int round = 0; round < (far ? 14 : 7) && !(settled[0] && settled[1]); round++) {
            constexpr float H = 1.5f;
            const auto now = body.pose(with(weights, want, -1, 0));
            std::vector<Body::Placed> out, ahead;
            for (int s = 0; s < 2; s++) {
                if (settled[s]) continue;
                if (round == 0) {
                    float3 lo{1e9f}, hi{-1e9f};
                    for (const Point& p : arm[s]) { const float3 q = at(p, now); lo = min(lo, q); hi = max(hi, q); }
                    lo -= float3{0.12f}; hi += float3{0.12f};            // (as far as it may go in these rounds, and the 7 cm below)
                    for (uint32_t i = 0; i < P.size(); i++) if (far || (all(greaterThan(P[i], lo)) && all(lessThan(P[i], hi)))) close[s].push_back(i);
                }
                float least = 1e9f; const Point* which = nullptr; float3 way{0};
                for (const Point& p : arm[s]) {
                    const float3 q = at(p, now);
                    float best = 0.0049f; int on = -1;                   // (within 7 cm)
                    for (uint32_t i : close[s]) { const float3 d = q - P[i]; const float f = dot(d, d); if (f < best) { best = f; on = (int) i; } }
                    if (on < 0) continue;
                    const float3 d = q - P[(size_t) on];
                    const float off = dot(d, N[(size_t) on]), beside = std::sqrt(std::max(best - off * off, 0.0f));
                    if (beside > 0.030f) continue;                       // past an edge, not over the cloth
                    if (off < least) { least = off; which = &p; way = N[(size_t) on]; }
                }
                const float need = GAP * body.size - least;
                // Both ways the shoulder can go, each as far as it helps; out is the easier. With nothing in the way: back again.
                if (!which) { for (float& w : want[s]) w *= 0.6f; settled[s] = want[s][0] < 0.05f && std::fabs(want[s][1]) < 0.05f; continue; }
                if (std::fabs(need) < 0.0006f || (need < 0 && want[s][0] == 0 && want[s][1] == 0)) { settled[s] = true; continue; }
                if (out.empty()) { out = body.pose(with(weights, want, 0, H)); ahead = body.pose(with(weights, want, 1, H)); }
                const float3 here = at(*which, now);
                const float a = dot(at(*which, out) - here, way) / H, b = 0.6f * dot(at(*which, ahead) - here, way) / H, sum = a * a + b * b;
                if (sum < 1e-9f) continue;
                const float by = std::min(std::max(need, -0.01f), 0.03f) / (sum + 4e-6f);
                const float steps[2] = {a * by, 0.6f * b * by};
                for (int k = 0; k < 2; k++) {
                    float& w = want[s][k];
                    const float to = w + steps[k];
                    // With room to spare what was given is only taken back: a hand is never drawn to the cloth.
                    if (need < 0) w = to * w <= 0 ? 0.0f : std::fabs(to) < std::fabs(w) ? to : w;
                    else w = std::min(std::max(to, k ? -MOST_AHEAD : 0.0f), k ? MOST_AHEAD : 40.0f);
                }
            }
        }
        for (int s = 0; s < 2; s++) for (int k = 0; k < 2; k++) {
            asks[s][k] = want[s][k];
            float& g = gives[s][k];
            // At once out of the way, gently back.
            g = far ? want[s][k] : g + (want[s][k] - g) * std::min(seconds / (std::fabs(want[s][k]) > std::fabs(g) ? 0.016f : 0.22f), 1.0f);
        }
        weights = with(weights, gives, -1, 0);
    }

private:
    static constexpr float GAP = 0.007f, MOST_AHEAD = 25;
    struct Point { float3 p{0}, n{0}; uint16_t bone[4] = {0, 0, 0, 0}; float share[4] = {0, 0, 0, 0}; };
    const Body& body;
    std::vector<Point> cover, arm[2];
    int moves[2][2] = {{0, 0}, {0, 0}};
    float plus[2] = {1, 1}, minus[2] = {1, 1};                           // degrees at a weight of 1 and of -1
    float asks[2][2] = {{0, 0}, {0, 0}}, gives[2][2] = {{0, 0}, {0, 0}};

    static float lowest(const Body& b, size_t from, size_t to) { float y = 1e9f; for (size_t v = from; v < to; v++) y = std::min(y, b.points[v].y); return y; }
    static bool near(const std::vector<float3>& to, const float3& p, float by) { for (const float3& q : to) { const float3 d = p - q; if (dot(d, d) < by * by) return true; } return false; }
    int control(const std::string& name) const {
        for (size_t i = 0; i < body.controls.size(); i++) if (body.controls[i] == name) return (int) i;
        throw std::runtime_error("the body has no control " + name);
    }
    Point point(size_t v) const {
        Point p;
        p.p = body.points[v]; p.n = body.normals[v];
        for (size_t c = 0; c < 4; c++) { p.bone[c] = body.boneOf[4 * v + c]; p.share[c] = body.weightOf[4 * v + c]; }
        return p;
    }
    static float3 at(const Point& p, const std::vector<Body::Placed>& placed) {
        float3 to{0};
        for (int c = 0; c < 4; c++) if (p.share[c] > 0) to += (placed[p.bone[c]].turn * p.p + placed[p.bone[c]].move) * p.share[c];
        return to;
    }
    static float3 facing(const Point& p, const std::vector<Body::Placed>& placed) {
        float3 to{0};
        for (int c = 0; c < 4; c++) if (p.share[c] > 0) to += placed[p.bone[c]].turn * p.n * p.share[c];
        return normalize(to);
    }
    // The weights with the arms moved by these degrees, and all by `more` in one way.
    std::vector<float> with(const std::vector<float>& weights, const float (&degrees)[2][2], int way, float more) const {
        std::vector<float> w = weights;
        for (int s = 0; s < 2; s++) for (int k = 0; k < 2; k++) {
            float& to = w[(size_t) moves[s][k]];
            const float now = to > 0 ? to * plus[k] : to * minus[k], then = now + degrees[s][k] + (k == way ? more : 0.0f);
            to = std::min(std::max(then > 0 ? then / plus[k] : then / minus[k], -1.0f), 1.0f);
        }
        return w;
    }
};

} // namespace avatar
