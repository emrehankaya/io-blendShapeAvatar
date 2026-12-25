// The clothes as they hang and swing (README, "Kumaş"). The folds of a pose (body.h, `shapes`) say how the cloth would lie if
// he held still; here it is late in following him, swings on when he stops, and gives way to a hand, a forearm or a shoe that
// would come through it. Only the arithmetic: the renderer draws the points this gives, motion_cli measures them.
//
// Worked out on a few thousand nodes of the shirt and of the trousers' hems, spread evenly over the cloth's own points; every
// point follows the nodes round it. A node is drawn to its place in the pose (loose at the hem, fast at the shoulders), no
// further from its neighbours than the cloth lets it, never into the body, and out of the arms and the shoes.
#pragma once

#include "body.h"

#include <queue>

namespace avatar {

class Cloth {
    using float3 = Body::float3;
    using quatf = Body::quatf;

public:
    std::vector<float3> points, normals;                                 // the clothes' own, in the axes at rest (the bones are still to turn them)

    explicit Cloth(const Body& b) : body(b) {
        const size_t n = b.shapes.empty() ? 0 : std::min(b.foldPoints, b.points.size());
        points.assign(b.points.begin(), b.points.begin() + (long) n);
        normals.assign(b.normals.begin(), b.normals.begin() + (long) n);
        restNormals = normals;
        boneOf.assign(b.boneOf.begin(), b.boneOf.begin() + (long) n * 4);
        weightOf.assign(b.weightOf.begin(), b.weightOf.begin() + (long) n * 4);
        if (!n) return;
        for (size_t i = 0; i < b.bones.size(); i++) names[b.bones[i].name] = (int) i;
        for (int side = 0; side < 2; side++) uppers[side].make(b, names.at(side ? "RUpperArm" : "LUpperArm"), names.at(side ? "RUpperArmLow" : "LUpperArmLow"), b.bones[(size_t) names.at(side ? "RForearm" : "LForearm")].joint, n);
        calves[0] = names.at("LCalf"); calves[1] = names.at("RCalf");
        spread(n);
        limbs();
        for (int side = 0; side < 2; side++) shoes[side].make(b, names.at(side ? "RFoot" : "LFoot"), names.at(side ? "RToe0" : "LToe0"), n);
    }

    // The clothes for the bones as they are placed now and the pose's folds; seconds since the last picture (0: as it lies, still).
    // False: nothing has moved enough to be seen.
    bool advance(const std::vector<Body::Placed>& placed, const std::vector<float>& folds, float seconds) {
        if (points.empty()) return false;
        const bool same = !fold(folds);
        const float moved = nodes.empty() ? 0.0f : swing(placed, seconds);
        if (same && moved < 1e-4f && !fresh) return false;
        fresh = false;
        spreadOut(placed, seconds);
        return true;
    }

    size_t nodeCount() const { return nodes.size(); }

private:
    enum Part { Trunk, SleeveL, SleeveR, HemL, HemR };
    struct Node {
        uint32_t vertex = 0;
        Part part = Trunk;
        float loose = 0;                                                 // 0 goes with the body, 1 hangs free
        float3 x{0}, v{0}, target{0}, was{0}, normal{0};
        quatf turn{1, 0, 0, 0};
        float given = 0;                                                 // how far the shoe holds it off, eased
        float3 shift{0}, tilt{0};                                        // what it is off its place, and how the cloth is tilted there, at rest's axes
    };
    struct Link { uint32_t a = 0, b = 0; };
    struct Follows { uint32_t node[4] = {0, 0, 0, 0}; float share[4] = {0, 0, 0, 0}; };
    // A limb of an arm as a round stick from a to b (given at rest, each end on its bone).
    struct Stick { int bone = 0; float3 a{0}, b{0}; float ra = 0, rb = 0; int side = 0; float3 A{0}, B{0}; };

    // What a shoe with its laces fills, in the foot's own place at rest: how far a point is outside it, on a grid. The laces'
    // loops and the opening are closed over, so that the hem lies on the shoe and not between them.
    struct Shoe {
        static constexpr float CELL = 0.004f, CLOSED = 0.012f;
        int foot = 0, size[3] = {0, 0, 0};
        float3 from{0};
        std::vector<float> off;

        size_t at(int x, int y, int z) const { return ((size_t) z * (size_t) size[1] + (size_t) y) * (size_t) size[0] + (size_t) x; }

        // Distances to the cells that are 0, cell after cell in both directions (a chamfer: right to some per cent).
        void reach(std::vector<float>& d) const {
            for (int way = 0; way < 2; way++)
                for (int k = 0; k < size[0] * size[1] * size[2]; k++) {
                    const int i = way ? size[0] * size[1] * size[2] - 1 - k : k, x = i % size[0], y = i / size[0] % size[1], z = i / size[0] / size[1];
                    float least = d[(size_t) i];
                    for (int c = -1; c <= 0; c++)
                        for (int b = -1; b <= 1; b++)
                            for (int a = -1; a <= 1; a++) {
                                if (c == 0 && (b > 0 || (b == 0 && a >= 0))) continue;
                                const int s = way ? -1 : 1, u = x + s * a, w = y + s * b, t = z + s * c;
                                if (u < 0 || w < 0 || t < 0 || u >= size[0] || w >= size[1] || t >= size[2]) continue;
                                least = std::min(least, d[at(u, w, t)] + CELL * std::sqrt((float) (a * a + b * b + c * c)));
                            }
                    d[(size_t) i] = least;
                }
        }

        void make(const Body& b, int foot_, int toes, size_t from_) {
            foot = foot_;
            auto on = [&](size_t v) {
                float w = 0;
                for (size_t c = 0; c < 4; c++) if (b.boneOf[4 * v + c] == foot || b.boneOf[4 * v + c] == toes) w += b.weightOf[4 * v + c];
                return w > 0.5f;
            };
            std::vector<uint32_t> faces;
            float3 lo{1e9f}, hi{-1e9f};
            for (size_t t = 0; t + 2 < b.indices.size(); t += 3) {
                const uint32_t i = b.indices[t], j = b.indices[t + 1], k = b.indices[t + 2];
                if (i < from_ || !on(i) || !on(j) || !on(k)) continue;
                for (uint32_t v : {i, j, k}) { faces.push_back(v); lo = min(lo, b.points[v]); hi = max(hi, b.points[v]); }
            }
            if (faces.empty()) return;
            const float edge = CLOSED + 4 * CELL;
            from = lo - edge;
            for (int c = 0; c < 3; c++) size[c] = (int) std::ceil((hi[c] - lo[c] + 2 * edge) / CELL) + 1;
            const size_t n = (size_t) size[0] * (size_t) size[1] * (size_t) size[2];
            std::vector<float> d(n, 1.0f);
            for (size_t t = 0; t < faces.size(); t += 3) {
                const float3 p = b.points[faces[t]], q = b.points[faces[t + 1]] - p, r = b.points[faces[t + 2]] - p;
                const int m = std::max(1, (int) std::ceil(std::max(length(q), length(r)) / (0.7f * CELL)));
                for (int i = 0; i <= m; i++) for (int j = 0; i + j <= m; j++) {
                    const float3 s = (p + q * ((float) i / (float) m) + r * ((float) j / (float) m) - from) / CELL;
                    d[at((int) s.x, (int) s.y, (int) s.z)] = 0;
                }
            }
            reach(d);
            // What can be reached from outside without coming near the shoe is outside.
            std::vector<uint8_t> outside(n, 0);
            std::vector<size_t> todo{0};
            outside[0] = 1;
            while (!todo.empty()) {
                const size_t i = todo.back(); todo.pop_back();
                const int x = (int) (i % (size_t) size[0]), y = (int) (i / (size_t) size[0] % (size_t) size[1]), z = (int) (i / (size_t) size[0] / (size_t) size[1]);
                const int next[6][3] = {{x - 1, y, z}, {x + 1, y, z}, {x, y - 1, z}, {x, y + 1, z}, {x, y, z - 1}, {x, y, z + 1}};
                for (const auto& p : next) {
                    if (p[0] < 0 || p[1] < 0 || p[2] < 0 || p[0] >= size[0] || p[1] >= size[1] || p[2] >= size[2]) continue;
                    const size_t j = at(p[0], p[1], p[2]);
                    if (!outside[j] && d[j] > CLOSED) { outside[j] = 1; todo.push_back(j); }
                }
            }
            std::vector<float> in(n), out(n);
            for (size_t i = 0; i < n; i++) { in[i] = outside[i] ? 0.0f : 1.0f; out[i] = outside[i] ? 1.0f : 0.0f; }
            reach(in); reach(out);
            off.resize(n);
            for (size_t i = 0; i < n; i++) off[i] = (outside[i] ? out[i] : -in[i]) + CLOSED;
            for (int axis = 0; axis < 3; axis++) for (int round = 0; round < 3; round++) {       // its steps evened out
                const size_t step = axis == 0 ? 1 : axis == 1 ? (size_t) size[0] : (size_t) size[0] * (size_t) size[1];
                const std::vector<float> was = off;
                for (size_t i = step; i + step < n; i++) off[i] = 0.25f * was[i - step] + 0.5f * was[i] + 0.25f * was[i + step];
            }
        }

        // How far p (at rest) is outside.
        float outside(const float3& p) const {
            if (off.empty()) return 1;
            const float3 s = (p - from) / CELL;
            for (int c = 0; c < 3; c++) if (s[c] < 0 || s[c] >= (float) size[c] - 1) return 1;
            const int x = (int) s.x, y = (int) s.y, z = (int) s.z;
            const float a = s.x - (float) x, b = s.y - (float) y, c = s.z - (float) z;
            float sum = 0;
            for (int k = 0; k < 8; k++)
                sum += off[at(x + (k & 1), y + (k >> 1 & 1), z + (k >> 2))] * (k & 1 ? a : 1 - a) * (k & 2 ? b : 1 - b) * (k & 4 ? c : 1 - c);
            return sum;
        }

        // How far p has to go along a way to be `gap` outside, at most `most`.
        float clears(float3 p, const float3& way, float gap, float most) const {
            float gone = 0;
            for (int k = 0; k < 10 && gone < most; k++) {
                const float need = gap - outside(p + way * gone);
                if (need < 0.0002f) break;
                gone += std::max(need, 0.0008f);
            }
            return std::min(gone, most);
        }
    };

    // How thick an upper arm is all round, from the shoulder to the elbow: the sleeve lies on it, not in it.
    struct UpperArm {
        static constexpr int ROUND = 40, LONG = 48;
        int bone = -1;
        float3 from{0}, along{0}, side{0}, other{0};
        float length = 1;
        std::vector<float> thick;

        void place(const float3& p, float& t, float& turn, float3& out, float& far) const {
            const float3 d = p - from;
            t = dot(d, along);
            const float3 r = d - along * t;
            far = std::sqrt(dot(r, r));
            out = far > 1e-5f ? r / far : side;
            turn = (std::atan2(dot(out, other), dot(out, side)) / (2 * (float) M_PI) + 1) * ROUND;
        }
        void make(const Body& b, int bone_, int low, const float3& to, size_t skinFrom) {
            bone = low;
            from = b.bones[(size_t) bone_].joint;
            length = avatar::Cloth::far(to - from);
            along = (to - from) / length;
            side = normalize(cross(along, float3{0, 0, 1})); other = cross(along, side);
            thick.assign(ROUND * LONG, 0.0f);
            for (size_t v = skinFrom; v < b.points.size(); v++) {
                float w = 0;
                for (size_t c = 0; c < 4; c++) if (b.boneOf[4 * v + c] == bone_ || b.boneOf[4 * v + c] == low) w += b.weightOf[4 * v + c];
                if (w < 0.5f) continue;
                float t, turn, far; float3 out;
                place(b.points[v], t, turn, out, far);
                const int k = (int) (t / length * LONG);
                if (k < 0 || k >= LONG) continue;
                for (int i = 0; i < 2; i++) { float& to_ = thick[(size_t) (k * ROUND + ((int) turn + i) % ROUND)]; to_ = std::max(to_, far); }
            }
            for (int round = 0; round < 6; round++) {                    // where no point of the skin is: as thick as beside it
                const std::vector<float> was = thick;
                for (int k = 0; k < LONG; k++) for (int i = 0; i < ROUND; i++) {
                    float& here = thick[(size_t) (k * ROUND + i)];
                    if (here > 0) continue;
                    for (const auto& [a, c] : {std::pair<int, int>{k, i + 1}, {k, i + ROUND - 1}, {k - 1, i}, {k + 1, i}}) if (a >= 0 && a < LONG) here = std::max(here, was[(size_t) (a * ROUND + c % ROUND)]);
                }
            }
        }
        // How far a point (the arm at rest) has to go out to lie `gap` over the skin, and the way.
        float clears(const float3& p, float gap, float3& out) const {
            float t, turn, far;
            place(p, t, turn, out, far);
            const float k = t / length * LONG - 0.5f;
            if (k < 2 || k > LONG * 0.80f) return 0;                      // (over the shoulder the cloth lies as it fell; at the elbow the arm bends)
            const int a = (int) k, b = (int) turn;
            const float x = k - (float) a, y = turn - (float) b;
            auto at = [&](int i, int j) { return thick[(size_t) (std::min(i, LONG - 1) * ROUND + j % ROUND)]; };
            const float skin = (at(a, b) * (1 - y) + at(a, b + 1) * y) * (1 - x) + (at(a + 1, b) * (1 - y) + at(a + 1, b + 1) * y) * x;
            return std::max(skin + gap - far, 0.0f) * smooth((k - 2) / 10);
        }
    };
    static float far(const float3& v) { return length(v); }

    const Body& body;
    UpperArm uppers[2];
    std::map<std::string, int> names;
    std::vector<float3> restNormals, laid, facing;                       // as they lie in the pose, before anything swings
    std::vector<uint16_t> boneOf;                                        // the clothes' own: the renderer lets the body's go
    std::vector<float> weightOf;
    std::vector<float> foldsNow;
    std::vector<Node> nodes;
    std::vector<Link> links;
    std::vector<Follows> follows;                                        // for each of the clothes' points
    std::vector<uint32_t> loosePoints;                                   // those that follow any node
    std::vector<float> sleeveOut;                                        // -1 where a point's normal looks at the arm (turned in at the cuff)
    std::vector<Stick> sticks;
    Shoe shoes[2];
    int calves[2] = {0, 0};
    std::vector<float> held;                                             // how far a hem's points are held off a shoe beside their nodes, eased
    bool fresh = true, placedOnce = false;

    static float smooth(float t) { t = std::min(std::max(t, 0.0f), 1.0f); return t * t * (3 - 2 * t); }

    // ---- made once ---------------------------------------------------------------------------------------------------
    void spread(size_t n) {
        const Body& b = body;
        // The cloth's points as one surface (split at the picture's seams), without what is turned in at the hems: that lies behind
        // its own outside, and its normal looks at the limb.
        std::map<std::array<float, 3>, uint32_t> places;
        std::vector<uint32_t> weld(n);
        for (size_t i = 0; i < n; i++) weld[i] = places.try_emplace({b.points[i].x, b.points[i].y, b.points[i].z}, (uint32_t) i).first->second;
        std::vector<std::vector<std::pair<uint32_t, float>>> beside(n);
        for (size_t t = 0; t + 2 < b.indices.size(); t += 3) {
            if (b.indices[t] >= n) continue;
            for (int c = 0; c < 3; c++) {
                const uint32_t i = weld[b.indices[t + c]], j = weld[b.indices[t + (c + 1) % 3]];
                if (i == j) continue;
                const float far = std::max(length(b.points[i] - b.points[j]), 1e-5f);
                beside[i].emplace_back(j, far); beside[j].emplace_back(i, far);
            }
        }
        auto joint = [&](const std::string& name) { return b.bones[(size_t) names.at(name)].joint; };
        const float high = joint("Spine2").y + 0.02f, shirtEnd = [&] { float y = 1e9f; for (size_t i = 0; i < b.under[0]; i++) y = std::min(y, b.points[i].y); return y; }();
        std::vector<Part> part(n, Trunk);
        std::vector<float> loose(n, 0.0f);
        std::vector<int> group(b.bones.size(), 0);                       // 1, 2: an arm's bones
        for (size_t i = 0; i < b.bones.size(); i++) {
            const std::string& s = b.bones[i].name;
            for (const char* w : {"UpperArm", "Forearm"}) if (s.compare(1, std::string::npos, w) == 0 || s.compare(1, std::string::npos, std::string(w) + "Low") == 0) group[i] = s[0] == 'L' ? 1 : 2;
        }
        for (size_t i = 0; i < n; i++) {
            const float3 p = b.points[i];
            if (i < b.under[0]) {
                float arm[3] = {0, 0, 0};
                for (size_t c = 0; c < 4; c++) arm[group[b.boneOf[4 * i + c]]] += b.weightOf[4 * i + c];
                const int side = arm[1] > arm[2] ? 1 : 2;
                if (arm[side] > 0.45f) {
                    part[i] = side == 1 ? SleeveL : SleeveR;
                    const float3 from = joint(side == 1 ? "LUpperArm" : "RUpperArm"), to = joint(side == 1 ? "LForearm" : "RForearm") - from;
                    loose[i] = 0.35f * smooth((dot(p - from, to) / dot(to, to) - 0.25f) / 0.45f);
                } else loose[i] = smooth((high - p.y) / (high - shirtEnd)) * (1 - smooth(arm[side] / 0.45f));
            } else if (i < b.under[1]) {
                part[i] = p.x > 0 ? HemL : HemR;
                const float knee = joint("LCalf").y, ankle = joint("LFoot").y;
                loose[i] = 0.45f * smooth((knee - 0.05f - p.y) / (knee - 0.05f - ankle));
            }
        }
        // What is turned in at a hem looks at the limb: it only follows.
        auto turnedIn = [&](size_t v) {
            const float3 p = b.points[v];
            float3 from, along{0, 1, 0};
            if (part[v] == Trunk) from = float3{0, 0, joint("Spine").z};
            else {
                const std::string s = part[v] == SleeveL || part[v] == HemL ? "L" : "R";
                from = joint(s + (part[v] >= HemL ? "Calf" : "UpperArm")); along = normalize(joint(s + (part[v] >= HemL ? "Foot" : "Forearm")) - from);
            }
            float3 out = p - from;
            out -= along * dot(out, along);
            return dot(b.normals[v], out) < 0.15f * length(out);
        };
        // The nodes: any point of the loose cloth not nearer than SPACE along the cloth to one chosen before it.
        follows.assign(n, {});
        std::vector<std::vector<std::pair<float, uint32_t>>> found(n);  // for a point: the nodes in reach, how far along the cloth
        std::vector<float> nearest(n, 1e9f);
        std::vector<uint32_t> seen(n, UINT32_MAX);
        std::vector<float> dist(n);
        for (size_t v = 0; v < n; v++) {
            if (weld[v] != v || loose[v] < 0.02f || beside[v].empty() || turnedIn(v)) continue;
            const float space = (part[v] >= HemL ? 0.016f : 0.022f) * b.size;
            if (nearest[v] < space) continue;
            const uint32_t k = (uint32_t) nodes.size();
            Node node;
            node.vertex = (uint32_t) v; node.part = part[v]; node.loose = loose[v];
            nodes.push_back(node);
            std::priority_queue<std::pair<float, uint32_t>, std::vector<std::pair<float, uint32_t>>, std::greater<>> todo;
            todo.emplace(0.0f, (uint32_t) v); dist[v] = 0; seen[v] = k;
            while (!todo.empty()) {
                const auto [far, i] = todo.top(); todo.pop();
                if (far > dist[i]) continue;
                nearest[i] = std::min(nearest[i], far);
                found[i].emplace_back(far, k);
                for (const auto& [j, step] : beside[i]) {
                    const float to = far + step;
                    if (to > 2.2f * space || (seen[j] == k && dist[j] <= to)) continue;
                    seen[j] = k; dist[j] = to;
                    todo.emplace(to, j);
                }
            }
        }
        for (size_t v = 0; v < n; v++) {
            auto& f = found[weld[v]];
            if (f.empty()) continue;
            if (weld[v] == v) std::sort(f.begin(), f.end());
            Follows& to = follows[v];
            const size_t many = std::min<size_t>(f.size(), 4);
            const float reach = f.size() > 4 ? f[4].first : 2.2f * 0.022f * b.size;
            float sum = 0;
            for (size_t c = 0; c < many; c++) { const float t = std::max(1 - f[c].first / std::max(reach, 1e-4f), 1e-3f); to.node[c] = f[c].second; sum += to.share[c] = t * t; }
            const float whole = smooth(loose[v] / 0.04f);                // (at the shoulders into what does not move)
            for (size_t c = 0; c < many; c++) to.share[c] *= whole / sum;
            loosePoints.push_back((uint32_t) v);
        }
        sleeveOut.assign(n, 1.0f);
        for (uint32_t v : loosePoints) if ((part[v] == SleeveL || part[v] == SleeveR) && turnedIn(v)) sleeveOut[v] = -1;
        std::map<std::pair<uint32_t, uint32_t>, int> pairs;
        for (uint32_t k = 0; k < nodes.size(); k++)
            for (const auto& [far, j] : found[nodes[k].vertex]) if (j != k && far < 1.7f * (nodes[k].part >= HemL ? 0.016f : 0.022f) * b.size && pairs.emplace(std::minmax(j, k), 1).second) links.push_back({std::min(j, k), std::max(j, k)});
    }

    // The arms from the elbow down, as sticks as thick as they are.
    void limbs() {
        const Body& b = body;
        for (int side = 0; side < 2; side++) {
            const std::string s = side ? "R" : "L";
            auto bone = [&](const std::string& n) { return names.at(s + n); };
            auto joint = [&](const std::string& n) { return b.bones[(size_t) bone(n)].joint; };
            auto add = [&](const std::string& on, const float3& from, const float3& to, float ra, float rb) { sticks.push_back({bone(on), from, to, ra * b.size, rb * b.size, side, {}, {}}); };
            const float3 elbow = joint("Forearm"), wrist = joint("Hand");
            add("Forearm", elbow, mix3(elbow, wrist, 0.45f), 0.043f, 0.042f);
            add("ForearmLow", mix3(elbow, wrist, 0.45f), wrist, 0.041f, 0.027f);
            for (const char* f : {"1", "2", "3", "4"}) {
                const std::string n = std::string("Finger") + f;
                const float3 root = joint(n), one = joint(n + "1"), two = joint(n + "2");
                add("Hand", mix3(wrist, root, 0.1f), root, 0.017f, 0.0135f);
                add(n, root, one, 0.0115f, 0.0100f);
                add(n + "1", one, two, 0.0100f, 0.0090f);
                add(n + "2", two, two + (two - one) * 0.75f, 0.0090f, 0.0080f);
            }
            add("Finger0", joint("Finger0"), joint("Finger01"), 0.017f, 0.0125f);
            add("Finger01", joint("Finger01"), joint("Finger02"), 0.0125f, 0.0110f);
            add("Finger02", joint("Finger02"), joint("Finger02") + (joint("Finger02") - joint("Finger01")) * 0.65f, 0.0110f, 0.0095f);
        }
    }
    static float3 mix3(const float3& a, const float3& b, float t) { return a + (b - a) * t; }

    // ---- at every picture --------------------------------------------------------------------------------------------
    // The folds of the pose. False: they are as they were (a change that moves no cloth by a tenth of a millimetre waits).
    bool fold(const std::vector<float>& folds) {
        if (foldsNow.size() == folds.size() && !laid.empty()) {
            float most = 0;
            for (size_t k = 0; k < folds.size(); k++) most = std::fmax(most, std::fabs(folds[k] - foldsNow[k]));
            if (most < 0.0015f) return false;
        }
        foldsNow = folds;
        const Body& b = body;
        const size_t n = points.size();
        laid.assign(b.points.begin(), b.points.begin() + (long) n);
        facing = restNormals;
        for (size_t k = 0; k < folds.size() && k < b.shapes.size(); k++) {
            const float w = folds[k], by = w * b.foldMost / 32767.0f, turn = w / 32767.0f;
            if (std::fabs(w) < 1e-4f) continue;
            const int16_t* from = b.folds.data() + k * b.foldPoints * 6;
            float* p = &laid[0].x;
            float* f = &facing[0].x;
            const float* rest = &restNormals[0].x;
            for (size_t i = 0; i < n; i++, from += 6, p += 3, f += 3, rest += 3)
                for (int c = 0; c < 3; c++) { p[c] += by * from[c]; f[c] += turn * from[3 + c] - w * rest[c]; }
        }
        return true;
    }

    void skinned(const std::vector<Body::Placed>& placed, uint32_t v, const float3& p, float3& to, quatf& turn) const {
        to = float3{0};
        quatf q{0, 0, 0, 0};
        for (size_t c = 0; c < 4; c++) {
            const float w = weightOf[4 * v + c];
            if (w <= 0) continue;
            const Body::Placed& b = placed[boneOf[4 * v + c]];
            to += (b.turn * p + b.move) * w;
            const float s = q.w * b.turn.w + dot(q.xyz, b.turn.xyz) < 0 ? -w : w;
            q.xyz += b.turn.xyz * s; q.w += b.turn.w * s;
        }
        turn = normalize(q);
    }

    // How deep p is in an arm, seen along the way out of the cloth: how far it has to go in for the arm to lie on it.
    static float under(const Stick& s, const float3& p, const float3& out, float gap) {
        // The nearest point of the stick's middle line to the line p + out * t.
        const float3 d = s.B - s.A, w = p - s.A;
        const float dd = dot(d, d), dn = dot(d, out), dw = dot(d, w), nw = dot(out, w), under_ = dd - dn * dn;
        float u = under_ > 1e-9f ? (dw - dn * nw) / under_ : 0.0f;
        u = std::min(std::max(u, 0.0f), 1.0f);
        const float3 c = s.A + d * u, g = p - c;
        const float r = s.ra + (s.rb - s.ra) * u + gap, along = dot(g, out), side2 = dot(g, g) - along * along;
        if (side2 >= r * r) return 0;
        const float half = std::sqrt(r * r - side2);
        return along <= -half ? 0.0f : along + half;                     // (in front of its nearer side: it goes behind it)
    }

    float swing(const std::vector<Body::Placed>& placed, float seconds) {
        bool jumped = !placedOnce;
        for (Node& n : nodes) {
            n.was = n.target;
            skinned(placed, n.vertex, laid[n.vertex], n.target, n.turn);
            n.normal = normalize(n.turn * facing[n.vertex]);
            const float3 by = n.target - n.was;
            if (dot(by, by) > 0.09f) jumped = true;
        }
        if (jumped) for (Node& n : nodes) { n.was = n.x = n.target; n.v = float3{0}; }
        placedOnce = true;
        for (Stick& s : sticks) { const Body::Placed& b = placed[(size_t) s.bone]; s.A = b.turn * s.a + b.move; s.B = b.turn * s.b + b.move; }
        const float size = body.size;
        float3 armBox[2][2] = {{float3{1e9f}, float3{-1e9f}}, {float3{1e9f}, float3{-1e9f}}};
        for (const Stick& s : sticks) for (const float3& p : {s.A, s.B}) { armBox[s.side][0] = min(armBox[s.side][0], p - float3{0.10f}); armBox[s.side][1] = max(armBox[s.side][1], p + float3{0.10f}); }
        if (seconds <= 0) for (Node& n : nodes) { n.x = n.target; n.v = float3{0}; n.was = n.target; }
        const int steps = seconds <= 0 ? 1 : std::min(std::max((int) std::ceil(std::min(seconds, 0.1f) * 120), 1), 8);
        const float h = seconds <= 0 ? 0.0f : std::min(seconds, 0.1f) / (float) steps;
        for (int step = 1; step <= steps; step++) {
            const float t = (float) step / (float) steps;
            std::vector<float3> before(nodes.size()), at(nodes.size());
            for (size_t i = 0; i < nodes.size(); i++) {
                Node& n = nodes[i];
                at[i] = n.was + (n.target - n.was) * t;
                before[i] = n.x;
                if (h <= 0) continue;
                // A spring to its place, quick where the cloth lies close, slow where it hangs; the air holds it back a little.
                const bool denim = n.part >= HemL;                       // stiff: it hardly swings
                const float w = denim ? 48.0f : 34.0f + (12.5f - 34.0f) * n.loose, damp = 2 * (denim ? 0.8f : 0.75f - 0.45f * n.loose) * w;
                const float3 goes = (n.target - n.was) / std::max(seconds, 1e-4f);
                const float3 a = (at[i] - n.x) * (w * w) + (goes - n.v) * damp - n.v * (0.9f * n.loose);
                n.v = (n.v + a * h) / (1 + 0.15f * damp * h);
                n.x += n.v * h;
            }
            for (int round = 0; round < 3; round++) {
                for (size_t k = 0; k < links.size(); k++) {
                    const Link& l = links[round & 1 ? links.size() - 1 - k : k];
                    Node &a = nodes[l.a], &b = nodes[l.b];
                    const float3 d = b.x - a.x, rest = at[l.b] - at[l.a];
                    const float now = length(d), was = length(rest), sum = a.loose + b.loose;
                    if (sum < 1e-4f || now < 1e-6f) continue;
                    const float over = now > was * 1.03f ? now - was * 1.03f : now < was * 0.88f ? now - was * 0.88f : 0.0f;
                    if (over == 0) continue;
                    const float3 by = d * (over / now / sum);
                    a.x += by * a.loose; b.x -= by * b.loose;
                }
                for (size_t i = 0; i < nodes.size(); i++) holds(nodes[i], at[i], placed, size, h > 0 ? 0.55f * h / 3 : 1.0f, armBox);
            }
            if (h > 0) for (size_t i = 0; i < nodes.size(); i++) {
                nodes[i].v = (nodes[i].x - before[i]) / h;
                const float fast = length(nodes[i].v);
                if (fast > 8) nodes[i].v *= 8 / fast;
            }
        }
        float most = 0;
        for (Node& n : nodes) {
            const float3 s = inverse(n.turn) * (n.x - n.target);
            most = std::max(most, length(s - n.shift));
            n.shift = s;
            n.tilt = float3{0};
        }
        // How the cloth is tilted at a node: the turn that takes the ways to its neighbours at their places to those now.
        std::vector<float> about(nodes.size(), 0.0f);
        for (const Link& l : links) {
            Node &a = nodes[l.a], &b = nodes[l.b];
            const float3 rest = b.target - a.target, now = b.x - a.x, turn = cross(rest, now);
            const float weight = dot(rest, rest);
            a.tilt += turn; b.tilt += turn;
            about[l.a] += weight; about[l.b] += weight;
        }
        for (size_t i = 0; i < nodes.size(); i++) {
            Node& n = nodes[i];
            // (a turn about the normal itself cannot be seen, one across it is seen by half of the neighbours: twice)
            n.tilt = about[i] > 0 ? inverse(n.turn) * (n.tilt * (2 / about[i])) : float3{0};
            const float far = length(n.tilt);
            if (far > 0.7f) n.tilt *= 0.7f / far;
        }
        return most;
    }

    // Where a node may not be: in the body under it, too far off its place, in an arm, in a shoe.
    void holds(Node& n, const float3& at, const std::vector<Body::Placed>& placed, float size, float give, const float3 (&reach)[2][2]) const {
        float3 off = n.x - at;
        const float most = (n.part == SleeveL || n.part == SleeveR ? 0.012f * n.loose / 0.35f : n.part >= HemL ? 0.003f + 0.018f * n.loose : 0.004f + 0.045f * n.loose) * size, far = length(off);
        if (far > most) off *= most / far;
        const float slack = (n.part == Trunk ? 0.002f + 0.012f * n.loose : n.part >= HemL ? 0.004f * n.loose : 0.0f) * size, in = dot(off, n.normal);
        if (in < -slack) off -= n.normal * (in + slack);
        n.x = at + off;
        if (n.part == HemL || n.part == HemR) {
            const Shoe& s = shoes[n.part == HemR];
            const Body::Placed& f = placed[(size_t) s.foot];
            const float3 way = offTheLeg(n.part == HemR, n.x, placed);
            const float want = s.clears(inverse(f.turn) * (n.x - f.move), inverse(f.turn) * way, 0.0085f * size, 0.03f);
            n.x += way * (n.given += std::min(std::max(want - n.given, -give), give));       // (never from one picture to the next at once)
            return;
        }
        float deep = 0;
        bool by[2];
        for (int a = 0; a < 2; a++) by[a] = all(greaterThan(n.x, reach[a][0])) && all(lessThan(n.x, reach[a][1]));
        if (by[0] || by[1]) for (const Stick& s : sticks) {
            if (!by[s.side]) continue;
            if ((n.part == SleeveL && s.side == 0) || (n.part == SleeveR && s.side == 1)) continue;       // (its own arm)
            const float3 m = (s.A + s.B) * 0.5f - n.x;
            const float reach = length(s.B - s.A) * 0.5f + s.ra + 0.06f;
            if (dot(m, m) > reach * reach) continue;
            deep = std::max(deep, under(s, n.x, n.normal, 0.003f * size));
        }
        if (deep > 0 && deep < 0.09f) n.x -= n.normal * std::min(deep, (0.010f + 0.022f * n.loose) * size + std::max(dot(n.x - at, n.normal), 0.0f));
    }

    // Out of a trouser leg at a place near its hem, and a little up it: the way the cloth gives when it comes to lie on the shoe.
    float3 offTheLeg(int right, const float3& p, const std::vector<Body::Placed>& placed) const {
        const Body::Placed& calf = placed[(size_t) calves[right]];
        const float3 knee = calf.turn * body.bones[(size_t) calves[right]].joint + calf.move, ankle = calf.turn * body.bones[(size_t) shoes[right].foot].joint + calf.move;
        const float3 up = normalize(knee - ankle), d = p - ankle, out = d - up * dot(d, up);
        return normalize(out / std::max(length(out), 1e-5f) + up * 0.45f);
    }

    // Every point after the nodes round it.
    void spreadOut(const std::vector<Body::Placed>& placed, float seconds) {
        points = laid;
        normals = facing;
        for (uint32_t v : loosePoints) {
            const Follows& f = follows[v];
            float3 by{0}, tilt{0};
            for (int c = 0; c < 4; c++) if (f.share[c] > 0) { by += nodes[f.node[c]].shift * f.share[c]; tilt += nodes[f.node[c]].tilt * f.share[c]; }
            const Part on = nodes[f.node[0]].part;
            if (on == SleeveL || on == SleeveR) {                        // never nearer to its own arm than it lies
                const float in = dot(by, facing[v]) / std::max(dot(facing[v], facing[v]), 1e-6f);
                if (sleeveOut[v] * in < 0) by -= facing[v] * in;
            }
            points[v] += by;
            normals[v] += cross(tilt, normals[v]);
        }
        // The hems on the shoes once more, point by point: what lies between two nodes.
        const float give = seconds > 0 ? 0.3f * std::min(seconds, 0.1f) : 1.0f;
        held.resize(points.size(), 0.0f);
        // The sleeves on the arms, the same way: turned in at the cuff a little nearer to the skin than outside.
        for (uint32_t v : loosePoints) {
            const Part on = nodes[follows[v].node[0]].part;
            if (on != SleeveL && on != SleeveR) continue;
            const UpperArm& arm = uppers[on == SleeveR];
            const Body::Placed& bone = placed[(size_t) arm.bone];
            float3 at, out;
            quatf turn;
            skinned(placed, v, points[v], at, turn);
            const float want = std::min(arm.clears(inverse(bone.turn) * (at - bone.move), (sleeveOut[v] > 0 ? 0.0038f : 0.0022f) * body.size, out), 0.03f);
            held[v] += std::min(std::max(want - held[v], -give), give);
            if (held[v] > 0) points[v] += inverse(turn) * (bone.turn * out) * held[v];
        }
        for (int side = 0; side < 2; side++) {
            const Shoe& s = shoes[side];
            if (s.off.empty()) continue;
            const float top = s.from.y + (float) s.size[1] * Shoe::CELL + 0.06f;
            const Body::Placed& foot = placed[(size_t) s.foot];
            for (size_t v = body.under[0]; v < body.under[1] && v < points.size(); v++) {
                if (body.points[v].y > top || (body.points[v].x > 0) != (side == 0)) continue;
                float3 at;
                quatf turn;
                skinned(placed, (uint32_t) v, points[v], at, turn);
                const float3 way = offTheLeg(side, at, placed);
                const float want = s.clears(inverse(foot.turn) * (at - foot.move), inverse(foot.turn) * way, 0.0060f * body.size, 0.012f);
                points[v] += inverse(turn) * way * (held[v] += std::min(std::max(want - held[v], -give), give));
            }
        }
    }
};

} // namespace avatar
