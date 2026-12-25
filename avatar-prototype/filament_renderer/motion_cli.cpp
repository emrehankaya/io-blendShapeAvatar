// Checks the body's walk and jump (body_motion.h) without drawing anything:
//
//   motion_cli <folder of body.txt> clothes
//   motion_cli <folder of body.txt> [out.csv] [alive.csv] [a place's .place ...]
//
// A made-up minute (walking slowly, fast, in long steps, stopping, jumping, going back) at 60 frames a second. The body is
// posed by the weights alone, as the renderer does, and measured: whether a standing foot stays where it is, whether a
// foot goes into the ground, whether he comes to rest as he began. One line a measure: name, value. Then the same minute
// alive: standing he breathes and shifts his weight, he talks with his hands and makes every gesture (names: alive_...).
// Then led about as with the keys, jumping on the move (names: led_...), and so over the ground of each place given, running
// into the things that stand there (names: <place>_...). With `clothes`, instead: whether a hand comes to be in the clothes.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <unordered_map>

#include "body_motion.h"
#include "cloth.h"

using namespace avatar;
using float3 = Body::float3;
static float length3(const float3& v) { return length(v); }

static size_t bodyGestures(const std::string& dir, const std::vector<std::string>& controls) {
    BodyMoves moves;
    moves.read(dir, controls);
    return moves.gestures.size();
}

// ground: not null, then he is led about with the keys over it (`as` names the run), running into whatever stands there.
static void minute(const Body& body, const std::string& dir, bool alive, const std::string& csvPath, const Ground* ground = nullptr, const std::string& named = "") {
    BodyMover mover(body, dir);
    if (ground) mover.ground = *ground;
    const int gestures = (int) bodyGestures(dir, body.controls);
    const std::string name = ground ? named + "_" : alive ? "alive_" : "";
    const char* as = name.c_str();
    float nearest = 1e9f, gone = 0;
    FILE* csv = csvPath.empty() ? nullptr : std::fopen(csvPath.c_str(), "w");
    auto bone = [&](const char* name) { for (size_t i = 0; i < body.bones.size(); i++) if (body.bones[i].name == name) return i; return (size_t) 0; };
    const size_t feet[2] = {bone("LFoot"), bone("RFoot")}, balls[2] = {bone("LToe0"), bone("RToe0")}, hips = bone("Pelvis"), head = bone("Head"), chest = bone("Spine2");
    // heel and ball of each foot at rest, as the mover has them
    BodyMotion none;
    none.alive = false;
    const std::vector<float> began = mover.advance(none, {}, 0);
    float3 heel[2], ball[2];
    for (int i = 0; i < 2; i++) { heel[i] = mover.shown[i].heel; ball[i] = mover.shown[i].ball; }
    float floor = 1e9f;
    for (const auto& [b, v] : body.soles) floor = std::min(floor, body.points[v].y);

    if (csv) {
        std::fprintf(csv, "t,x,z,heading,speed,hipsY,headX,headY,headZ,leftStands,rightStands,heelLY,ballLY,heelRY,ballRY,missL,missR,pitchL,pitchR,low");
        for (const std::string& c : body.controls) std::fprintf(csv, ",%s", c.c_str());
        std::fprintf(csv, "\n");
    }
    const float dt = 1 / 60.0f;
    float off = 0, slid = 0, sunk = 0, fastest = 0, jerk = 0, highest = 0, leftGround = 0, limit = 0, far = 0;
    std::string offAt, jerkOf, slidAt, sunkAt, nodsAt;
    float nod[2][3] = {{0, 0, 0}, {0, 0, 0}}, nods = 0;
    float3 stood[2]{}, was[2]{};
    bool stands[2] = {false, false};
    float misses[2] = {0, 0};
    std::vector<float> before, before2, leans;                           // leans: how far the chest tips to his side while he walks, degrees
    std::vector<float> now;
    const float rest = body.bones[hips].joint.y;
    for (int f = 0; f < 86 * 60; f++) {
        const float t = (float) f * dt;
        BodyMotion m;
        m.walk = (t > 1 && t < 22) || (t > 27 && t < 40) || (t > 46 && t < 58);
        m.speed = t < 12 ? 1.1f : t < 22 ? 1.6f : t < 40 ? 0.7f : 1.2f;
        m.step = t > 46 ? 1.25f : 1.0f;
        m.jumps = (t > 42) + (t > 52) + (t > 66);
        m.jumpHeight = t > 60 ? 0.45f : 0.25f;
        m.home = t > 58.5f ? 1 : 0;
        m.alive = alive;
        m.talk = alive && ((t > 14 && t < 25) || (t > 60 && t < 65)) ? 0.8f : 0;
        m.gestures = alive ? (int) (t / 4.7f) : 0;
        m.gesture = gestures > 0 ? m.gestures % gestures : -1;
        if (ground) {
            // A key or two held for a while, let go of now and then; every fourth time he jumps, too.
            const int n = (int) (t / 1.3f);
            const float a = 2.399963f * (float) n;
            const bool rests = n % 5 == 4 || t > 80;
            m.walk = false; m.home = 0;
            m.speed = n % 3 == 0 ? 1.8f : 1.15f;
            m.steer[0] = rests ? 0 : std::round(1.4f * std::sin(a)); m.steer[1] = rests ? 0 : std::round(1.4f * std::cos(a));
            const float l = std::hypot(m.steer[0], m.steer[1]);
            if (l > 1) { m.steer[0] /= l; m.steer[1] /= l; }
            m.jumps = t > 78 ? 15 : n / 4;
        }
        const float fromX = mover.x(), fromZ = mover.z();
        now = mover.advance(m, {}, dt);
        if (ground) { nearest = std::min(nearest, ground->at(mover.x(), mover.z())); gone += std::hypot(mover.x() - fromX, mover.z() - fromZ); }
        const auto placed = body.pose(now);
        auto at = [&](size_t b, const float3& p) { return placed[b].turn * p + placed[b].move; };
        if (mover.speed() > 0.2f && t < 12) {                            // (no jump yet, and no gesture that bends him)
            const float3 up = placed[chest].turn * float3{0, 1, 0};
            leans.push_back(std::fabs(std::atan2(up.x * std::cos(mover.heading()) - up.z * std::sin(mover.heading()), up.y)) * 57.29578f);
        }
        float low = 1e9f;
        for (const auto& [b, v] : body.soles) low = std::min(low, at((size_t) b, body.points[v]).y);
        if (floor - low > sunk) { sunk = floor - low; char s[64]; std::snprintf(s, 64, "%.2f s", t); sunkAt = s; }
        leftGround = std::max(leftGround, low - floor);
        for (int i = 0; i < 2; i++) {
            const float3 h = at(feet[i], heel[i]), b = at(balls[i], ball[i]);
            const float miss = std::max(length(h - mover.shown[i].heel), length(b - mover.shown[i].ball));
            if (miss > off) { off = miss; char s[64]; std::snprintf(s, 64, "%.2f s, foot %d, pitch %.0f", t, i, mover.shown[i].pitch); offAt = s; }
            const bool on = mover.shown[i].stands;
            // The point it stands on: the heel while the toes are up, else the ball.
            const float3 point = mover.shown[i].pitch > 0 ? h : b;
            const bool same = on && stands[i] && (mover.shown[i].pitch > 0) == (was[i].x > 0);
            if (!same) stood[i] = point;
            else if (const float by = std::hypot(point.x - stood[i].x, point.z - stood[i].z); by > slid) {
                slid = by; char s[64]; std::snprintf(s, 64, "%.2f s, foot %d", t, i); slidAt = s;
            }
            stands[i] = on;
            misses[i] = miss;
            was[i].x = mover.shown[i].pitch > 0 ? 1.0f : -1.0f;
        }
        const float3 hip = at(hips, body.bones[hips].joint), top = at(head, body.bones[head].joint);
        highest = std::max(highest, hip.y - rest);
        fastest = std::max(fastest, mover.speed());
        far = std::max(far, std::max(std::fabs(mover.x()), std::fabs(mover.z())));
        for (size_t c = 0; c < now.size(); c++) {
            limit = std::max(limit, std::fabs(now[c]));
            if (before2.empty() || body.controls[c] == "hipsTurn") continue;
            const float jump = std::fabs(now[c] - 2 * before[c] + before2[c]);
            if (jump > jerk) { jerk = jump; char s[64]; std::snprintf(s, 64, "%s at %.2f s", body.controls[c].c_str(), t); jerkOf = s; }
        }
        // The head as the renderer is given it: how much its speed changes in one picture, degrees (standing, not jumping).
        for (int k = 0; k < 3; k++) {
            const float turned = mover.head[k];
            if (f > 1 && !m.walk && !ground && hip.y - rest < 0.02f)
                if (const float jump = std::fabs(turned - 2 * nod[0][k] + nod[1][k]); jump > nods) { nods = jump; char s[64]; std::snprintf(s, 64, "%.2f s, axis %d", t, k); nodsAt = s; }
            nod[1][k] = nod[0][k]; nod[0][k] = turned;
        }
        before2 = before; before = now;
        if (csv) {
            std::fprintf(csv, "%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.1f,%.1f,%.4f", t, mover.x(), mover.z(), mover.heading(), mover.speed(), hip.y - rest, top.x, top.y, top.z,
                         mover.shown[0].stands, mover.shown[1].stands, mover.shown[0].heel.y - floor, mover.shown[0].ball.y - floor, mover.shown[1].heel.y - floor, mover.shown[1].ball.y - floor,
                         misses[0], misses[1], mover.shown[0].pitch, mover.shown[1].pitch, low - floor);
            for (float w : now) std::fprintf(csv, ",%.5f", w);
            std::fprintf(csv, "\n");
        }
    }
    if (csv) std::fclose(csv);
    float left = 0;                                                      // (beside how he stood first: at rest, too, the arms are held off the clothes)
    for (size_t c = 0; c < now.size(); c++) left = std::max(left, std::fabs(now[c] - began[c]));
    std::printf("%sfoot_from_where_it_should_be_mm %.3f (%s)\n", as, off * 1000, offAt.c_str());
    std::printf("%sstanding_foot_slides_mm %.3f (%s)\n", as, slid * 1000, slidAt.c_str());
    std::printf("%sfoot_in_the_ground_mm %.3f (%s)\n", as, sunk * 1000, sunkAt.c_str());
    std::printf("%sfeet_off_the_ground_mm %.1f\n", as, leftGround * 1000);
    std::printf("%ships_highest_mm %.1f\n", as, highest * 1000);
    std::printf("%sfastest_m_s %.3f\n", as, fastest);
    std::sort(leans.begin(), leans.end());
    if (!leans.empty()) std::printf("%swalking_the_chest_tips_degrees %.2f\n", as, leans[(size_t) (0.95f * (float) (leans.size() - 1))]);
    std::printf("%sfarthest_m %.3f\n", as, far);
    std::printf("%slargest_step_of_a_weight %.4f (%s)\n", as, jerk, jerkOf.c_str());
    if (!ground) std::printf("%slargest_step_of_the_head_degrees %.3f (%s)\n", as, nods, nodsAt.c_str());
    std::printf("%slargest_weight %.3f\n", as, limit);
    std::printf("%sleft_at_the_end %.4f\n", as, left);
    if (ground) std::printf("%snearest_thing_m %.3f\n%swalked_m %.1f\n", as, nearest, as, gone);
}

// Every finger by itself: how far its own tip goes with each of its controls (the least of them), and how far any other
// finger goes along.
static void fingers(const Body& body) {
    const std::pair<const char*, char> digits[5] = {{"thumb", '0'}, {"index", '1'}, {"middle", '2'}, {"ring", '3'}, {"little", '4'}};
    float least = 1e9f, others = 0;
    size_t controls = 0;
    const auto rest = body.pose(std::vector<float>(body.controls.size(), 0.0f));
    for (size_t c = 0; c < body.controls.size(); c++) {
        const std::string& name = body.controls[c];
        for (const auto& [digit, number] : digits) {
            if (name.rfind(digit, 0) != 0) continue;
            controls++;
            std::vector<float> w(body.controls.size(), 0.0f);
            w[c] = 1;
            const auto now = body.pose(w);
            const char side = name.compare(name.size() - 5, 5, "Right") == 0 ? 'R' : 'L';
            float own = 0;
            for (size_t v = 0; v < body.points.size(); v += 3) {         // each point with the bone it hangs on most
                const size_t b = body.boneOf[4 * v];
                const std::string& bone = body.bones[b].name;
                if (bone.compare(1, 6, "Finger") != 0) continue;
                const float by = length(now[b].turn * body.points[v] + now[b].move - rest[b].turn * body.points[v] - rest[b].move);
                float& to = bone[0] == side && bone[7] == number ? own : others;
                to = std::max(to, by);
            }
            least = std::min(least, own);
        }
    }
    std::printf("finger_controls %zu\nfinger_moves_at_least_mm %.1f\nother_fingers_go_along_mm %.3f\n", controls, least * 1000, others * 1000);
}

// Sent back to the middle from 24 spots all over a place, behind its things too: he walks round them and gets there.
static void comesBack(const Body& body, const std::string& dir, const Ground& ground, const std::string& name) {
    float nearest = 1e9f, left = 0, longest = 0;
    int spots = 0;
    for (int i = 0; spots < 24 && i < 400; i++) {
        const float x = 5.6f * (std::fmod(0.5f + 0.754878f * (float) i, 1.0f) - 0.5f), z = 5.6f * (std::fmod(0.5f + 0.569840f * (float) i, 1.0f) - 0.5f);
        float gx = 0, gz = 0;
        if (std::hypot(x, z) < 1.8f || ground.at(x, z) < BodyMover::WIDE || !ground.round(x, z, gx, gz, BodyMover::WIDE)) continue;
        spots++;
        BodyMover mover(body, dir);
        mover.ground = ground;
        mover.place(x, z, 2.4f * (float) i);
        BodyMotion m;
        m.alive = false;
        mover.advance(m, {}, 1 / 60.0f);
        m.home = 1;
        float t = 0;
        for (; t < 25 && (t < 1 || mover.speed() > 0.01f || std::hypot(mover.x(), mover.z()) > 0.1f); t += 1 / 60.0f) {
            mover.advance(m, {}, 1 / 60.0f);
            nearest = std::min(nearest, ground.at(mover.x(), mover.z()));
        }
        left = std::max(left, std::hypot(mover.x(), mover.z()));
        longest = std::max(longest, t);
    }
    std::printf("%s_back_from_spots %d\n%s_back_nearest_thing_m %.3f\n%s_back_left_m %.3f\n%s_back_longest_s %.1f\n",
                name.c_str(), spots, name.c_str(), nearest, name.c_str(), left, name.c_str(), longest);
}

// How far the hands and forearms are in the clothes, as they are drawn.
struct Through {
    const Body& body;
    std::vector<uint32_t> hands;                                         // the skin from the elbow down, every fourth point
    std::vector<uint8_t> trunk;                                          // of the clothes' points: neither sleeve nor turned in
    float handMost = 0;
    double handSum = 0; size_t pictures = 0, handPictures = 0;
    std::string handAt;

    explicit Through(const Body& b) : body(b) {
        const size_t n = b.foldPoints;
        auto of = [&](size_t v, std::initializer_list<const char*> with) {
            float w = 0;
            for (size_t c = 0; c < 4; c++) for (const char* s : with) if (b.bones[b.boneOf[4 * v + c]].name.compare(1, std::strlen(s), s) == 0) { w += b.weightOf[4 * v + c]; break; }
            return w;
        };
        trunk.assign(n, 0);
        size_t every = 0;
        for (size_t v = 0; v < n; v++) trunk[v] = of(v, {"UpperArm", "Forearm"}) < 0.25f;
        // What is turned in at a hem looks at the body: not the cloth's outside.
        float calf[2] = {0, 0}, calfZ = 0;
        for (const auto& q : b.bones) { if (q.name == "LCalf") { calf[0] = q.joint.x; calfZ = q.joint.z; } if (q.name == "RCalf") calf[1] = q.joint.x; }
        for (size_t v = 0; v < n; v++) {
            const float3 p = b.points[v], c = v < b.under[0] ? float3{0, 0, -0.06f} : float3{calf[p.x > 0 ? 0 : 1], 0, calfZ};
            const bool low = v < b.under[0] ? p.y < -0.66f : p.y < b.ground + 0.2f;
            if (low && (p.x - c.x) * b.normals[v].x + (p.z - c.z) * b.normals[v].z < 0) trunk[v] = 0;
        }
        for (size_t v = n; v < b.points.size(); v++) {
            if (of(v, {"Forearm", "Hand", "Palm", "Finger"}) > 0.9f) { if (every++ % 4 == 0) hands.push_back((uint32_t) v); }
        }
    }
    static float3 at(const Body& b, const std::vector<Body::Placed>& placed, size_t v, const float3& p, bool way = false) {
        float3 to{0};
        for (size_t c = 0; c < 4; c++) { const float w = b.weightOf[4 * v + c]; if (w > 0) { const auto& q = placed[b.boneOf[4 * v + c]]; to += (way ? q.turn * p : q.turn * p + q.move) * w; } }
        return to;
    }
    void add(const std::vector<Body::Placed>& placed, const std::vector<float3>& points, const std::vector<float3>& normals, const std::string& when) {
        constexpr float CELL = 0.02f;
        std::vector<float3> P(points.size()), N(points.size());
        std::unordered_map<uint64_t, std::vector<uint32_t>> grid;
        auto key = [](const std::array<int, 3>& c) { return (uint64_t) (uint32_t) (c[0] + 100000) << 42 ^ (uint64_t) (uint32_t) (c[1] + 100000) << 21 ^ (uint64_t) (uint32_t) (c[2] + 100000); };
        auto cell = [&](const float3& p) { return std::array<int, 3>{(int) std::floor(p.x / CELL), (int) std::floor(p.y / CELL), (int) std::floor(p.z / CELL)}; };
        for (size_t v = 0; v < points.size(); v++) {
            P[v] = at(body, placed, v, points[v]); N[v] = normalize(at(body, placed, v, normals[v], true));
            if (trunk[v]) grid[key(cell(P[v]))].push_back((uint32_t) v);
        }
        auto deep = [&](const float3& p, float reach) {                  // under the cloth's outside; 0: outside
            const auto c = cell(p);
            const int r = (int) std::ceil(reach / CELL);
            float best = reach * reach; int on = -1;
            for (int x = -r; x <= r; x++) for (int y = -r; y <= r; y++) for (int z = -r; z <= r; z++) {
                const auto g = grid.find(key({c[0] + x, c[1] + y, c[2] + z}));
                if (g == grid.end()) continue;
                for (uint32_t v : g->second) { const float3 d = p - P[v]; const float far = dot(d, d); if (far < best) { best = far; on = (int) v; } }
            }
            if (on < 0) return 0.0f;
            const float3 d = p - P[(size_t) on];
            const float far = -dot(d, N[(size_t) on]);
            // (straight under it, not beside an edge; what is turned in at a hem looks the other way and lies next to its outside)
            return far > 0.8f * std::sqrt(best) && far > 0.0025f ? far : 0.0f;
        };
        pictures++;
        size_t in = 0;
        for (uint32_t v : hands) { const float d = deep(at(body, placed, v, body.points[v]), 0.05f); if (d > 0.0025f) in++; if (d > handMost) { handMost = d; handAt = when; } }
        handPictures += in > 2; handSum += (double) in / (double) hands.size();
    }
};

// The arms and the clothes: standing, walking at three speeds, turning sharply, talking, jumping, every gesture; one picture in six.
static void clothes(const Body& body, const std::string& dir) {
    const int gestures = (int) bodyGestures(dir, body.controls);
    double seconds = 0; size_t pictures = 0;
    auto run = [&](const std::string& name, float length, float from, auto set) {
        BodyMover mover(body, dir);
        mover.ground = Ground();
        mover.place(0, from, 0);
        Cloth cloth(body);
        Through through(body);
        std::vector<float3> before;
        float wildest = 0;
        for (int k = 0; k < (int) (length * 60); k++) {
            BodyMotion m;
            m.alive = true;
            set(m, (float) k / 60);
            const auto start = std::chrono::steady_clock::now();
            const auto placed = body.pose(mover.advance(m, {}, 1 / 60.0f));
            cloth.advance(placed, body.folded(placed), 1 / 60.0f);
            seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); pictures++;
            for (size_t i = 0; i < cloth.points.size() && i < before.size(); i += 7) wildest = std::max(wildest, length3(cloth.points[i] - before[i]));
            before = cloth.points;
            char when[32]; std::snprintf(when, sizeof when, "%.2f s", (double) k / 60);
            if (k % 6 == 0) through.add(placed, cloth.points, cloth.normals, when);
        }
        std::printf("clothes_%s_hand_in_mm %.1f (%s)\nclothes_%s_pictures_with_a_hand_in_percent %.1f\nclothes_%s_moves_at_most_mm_a_picture %.1f\n", name.c_str(), through.handMost * 1000, through.handAt.c_str(), name.c_str(),
                    100.0 * (double) through.handPictures / (double) std::max<size_t>(through.pictures, 1), name.c_str(), wildest * 1000);
    };
    run("standing", 40, 0, [](BodyMotion&, float) {});
    for (float v : {0.6f, 1.15f, 1.75f}) run("walking_" + std::to_string((int) (v * 100 + 0.5f)), 4.7f / v, -2.5f, [v](BodyMotion& m, float) { m.steer[1] = 1; m.speed = v; });
    run("turning", 20, 0, [](BodyMotion& m, float t) { const float a = 2.4f * std::floor(t / 1.4f); m.steer[0] = std::sin(a); m.steer[1] = std::cos(a); });
    run("talking", 25, 0, [](BodyMotion& m, float) { m.talk = 0.8f; });
    run("jumping", 6, 0, [](BodyMotion& m, float t) { m.jumps = (t > 1) + (t > 3.5f); });
    run("gestures", 5.5f * (float) gestures, 0, [](BodyMotion& m, float t) { m.gestures = (int) (t / 5.5f) + 1; m.gesture = m.gestures - 1; });
    std::printf("clothes_and_body_ms_a_picture %.2f\n", 1000 * seconds / (double) std::max<size_t>(pictures, 1));
}

// The ground of a place (assets/core/places/<name>.place), as the renderer has it.
static Ground groundOf(const std::string& path) {
    std::ifstream about(path);
    struct Piece { std::string picture, kind; size_t start = 0, count = 0; };
    std::vector<Piece> pieces;
    size_t vertices = 0, corners = 0;
    for (std::string line, key; std::getline(about, line);) {
        std::istringstream in(line);
        in >> key;
        if (key == "mesh") in >> vertices >> corners;
        else if (key == "piece") { Piece p; in >> p.picture >> p.kind >> p.start >> p.count; pieces.push_back(p); }
    }
    std::ifstream file(path.substr(0, path.size() - 6) + "_mesh.bin", std::ios::binary);
    std::vector<char> mesh(vertices * 28 + corners * 4);
    if (!file.read(mesh.data(), (std::streamsize) mesh.size())) throw std::runtime_error("cannot read the mesh of " + path);
    std::vector<uint32_t> index(corners), floor, things;
    std::memcpy(index.data(), mesh.data() + vertices * 28, corners * 4);
    for (const Piece& p : pieces)
        if (p.picture != "dome") { auto& to = p.kind == "floor" ? floor : things; to.insert(to.end(), index.begin() + (long) p.start, index.begin() + (long) (p.start + p.count)); }
    auto corner = [&](const std::vector<uint32_t>& of) { return [&mesh, &of](size_t i, float* p) { std::memcpy(p, mesh.data() + (size_t) of[i] * 28, 12); }; };
    return Ground(floor.size(), corner(floor), things.size(), corner(things));
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: motion_cli <folder of body.txt> [out.csv] [alive.csv] [a place's .place ...]\n"); return 1; }
    Body body;
    body.read(argv[1]);
    if (argc > 2 && std::string(argv[2]) == "clothes") { clothes(body, argv[1]); return 0; }        // (that alone)
    fingers(body);
    minute(body, argv[1], false, argc > 2 ? argv[2] : "");
    minute(body, argv[1], true, argc > 3 ? argv[3] : "");
    minute(body, argv[1], true, "", std::make_unique<Ground>().get(), "led");
    {
        // A made-up room with a wall across it, 3 m long and 0.9 m from the middle, one before him and one behind.
        const float f[6][3] = {{-3, 0, -3}, {3, 0, -3}, {3, 0, 3}, {-3, 0, -3}, {3, 0, 3}, {-3, 0, 3}};
        float w[12][3];
        for (int k = 0; k < 12; k++) {
            const float corner[6][2] = {{-1.5f, 0}, {1.5f, 0}, {1.5f, 1}, {-1.5f, 0}, {1.5f, 1}, {-1.5f, 1}};
            w[k][0] = corner[k % 6][0]; w[k][1] = corner[k % 6][1]; w[k][2] = k < 6 ? -0.9f : 0.9f;
        }
        const Ground walls(6, [&](size_t i, float* p) { std::memcpy(p, f[i], 12); }, 12, [&](size_t i, float* p) { std::memcpy(p, w[i], 12); });
        minute(body, argv[1], true, "", &walls, "walls");
        comesBack(body, argv[1], walls, "walls");
    }
    for (int i = 4; i < argc; i++) {
        const std::string path = argv[i], file = path.substr(path.rfind('/') + 1);
        const Ground ground = groundOf(path);
        minute(body, argv[1], true, "", &ground, file.substr(0, file.size() - 6));
        comesBack(body, argv[1], ground, file.substr(0, file.size() - 6));
    }
    return 0;
}
