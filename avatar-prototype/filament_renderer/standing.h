// How he stands and talks: a real person listening and talking, his fingers too (stand.txt, stand.u8: tools/body/talking.py, from BEAT
// by Haiyang Liu and others, Apache License 2.0; README, "Konuşma kaydı"). It plays on as it was recorded, and goes over to another
// place of it, as it is or in a mirror, in a moment his hands rest in, at the end of a stretch, when he begins to talk and when he
// falls silent. Only the arithmetic; body_motion.h uses it.
#pragma once

#include "body_moves.h"
#include "carry.h"

namespace avatar {

class Standing {
    using M = BodyMoves;
    using Frame = BodyMoves::Frame;

public:
    Standing(const std::string& dir, const std::vector<std::string>& controls, const std::vector<float>& degrees) : n(controls.size()) {
        takes.read(dir, controls, "stand");
        counts.assign(n + M::FREE, 0.0f);
        for (const M::Clip& c : takes.clips) {
            for (size_t k : c.channels) counts[k] = k < n ? degrees[k] / 25 : k >= n + M::PelvisTurn ? 1 / 12.0f : 1 / 0.05f;
            for (float at : c.marks) for (bool mirrored : {false, true}) {
                if (at > c.seconds - 3) continue;
                places.push_back({&c, at, mirrored, {}});
                takes.at(c, at * RATE, mirrored, places.back().pose);
            }
        }
        for (size_t k = 0; k < n; k++) if (takes.digits[k]) counts[k] *= 0.3f;
        for (bool talks : {false, true}) if (std::none_of(places.begin(), places.end(), [&](const Place& p) { return talking(p) == talks; })) throw std::runtime_error("nothing of him " + std::string(talks ? "talking" : "standing") + " in " + dir + "/stand.txt");
    }
    Standing(const Standing&) = delete;
    Standing& operator=(const Standing&) = delete;

    bool has(size_t channel) const { return counts[channel] != 0; }

    // The pose so many seconds on. dice: a number from 0 to 1, another one every time it is called.
    template <class Dice> const Frame& pose(bool talks, float seconds, Dice dice) {
        if (!here || talks != talking(*here)) goes(talks, dice);
        at += seconds * pace;
        // Anywhere but at the end he waits for a moment of rest; there he has to go.
        if (at > here->clip->seconds - 0.10f || (at > until && rests())) goes(talks, dice);
        takes.at(*here->clip, at * RATE, here->mirrored, now);
        takes.at(*here->clip, at * RATE + 1, here->mirrored, ahead);
        carry.over(now, ahead, 1 / (RATE * pace), seconds, 6.5f);
        return now;
    }

private:
    static constexpr float RATE = 30;                                    // pictures a second in the recording
    struct Place { const M::Clip* clip; float at; bool mirrored; Frame pose; };
    size_t n;
    BodyMoves takes;
    std::vector<Place> places;                                           // where he can go on from
    const Place* here = nullptr;
    std::array<const Place*, 6> was{};
    float at = 0, until = 0, pace = 1;                                   // in the clip, seconds; from when he may go elsewhere
    std::vector<float> counts;
    Frame now, ahead;
    Carry carry;

    static bool talking(const Place& p) { return p.clip->kind == M::Kind::Talk; }
    bool rests() const { for (float m : here->clip->marks) if (std::fabs(m - at) < 0.05f) return true; return false; }

    template <class Dice> void goes(bool talks, Dice dice) {
        const Place* best = nullptr;
        float least = 1e9f;
        for (const Place& p : places) {
            if (talking(p) != talks || &p == here) continue;
            float far = 2.5f * dice();
            // (not what he has just done)
            for (const Place* w : was) if (w && w->clip == p.clip && std::fabs(w->at - p.at) < 6) far += w->mirrored == p.mirrored ? 6.0f : 1.5f;
            if (here && here->clip == p.clip && here->mirrored == p.mirrored && std::fabs(at - p.at) < 3) far += 8;
            if (!now.empty()) for (size_t c = 0; c < counts.size() && far < least; c++) if (counts[c] != 0) { const float d = (p.pose[c] - now[c]) * counts[c]; far += 0.6f * d * d; }
            if (far < least) { least = far; best = &p; }
        }
        for (size_t k = was.size() - 1; k > 0; k--) was[k] = was[k - 1];
        was[0] = here = best;
        at = best->at;
        until = at + (talks ? 14 + 16 * dice() : 5 + 6 * dice());
        pace = 0.95f + 0.10f * dice();
        carry.meets();
    }
};

} // namespace avatar
