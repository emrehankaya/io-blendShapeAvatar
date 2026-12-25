// How he walks: real steps of a real person (walk.txt, walk.u8: tools/body/recorded.py, from the 100STYLE Dataset by Ian Mason,
// CC BY 4.0), one put after the other (README, "Yürüyüş kaydı"). Whenever a heel touches down, the step is looked for that is
// as fast and turns as much as he is to now, and begins as the last one ended; a step that followed the last one in the
// recording fits best of all, so he often walks on as the person did. What two steps differ by where they meet dies away over
// the next few pictures. Only the arithmetic; body_motion.h uses it, and sees to where the feet stand on the ground.
#pragma once

#include "body_moves.h"
#include "carry.h"

namespace avatar {

class Walk {
    using M = BodyMoves;
    using Frame = BodyMoves::Frame;

public:
    static constexpr float RATE = 60;                                    // pictures a second in the recordings

    Walk(const std::string& dir, const std::vector<std::string>& controls, const std::vector<float>& degrees) : n(controls.size()) {
        takes.read(dir, controls, "walk");
        for (const M::Line& l : takes.steps)
            for (int mirrored = 0; mirrored < 2; mirrored++) {
                Step s{&takes.clips[l.clip], (float) l.at, (float) l.moments, (float) l.off / (float) l.moments, l.side ^ mirrored, mirrored != 0, l.speed, mirrored ? -l.turning : l.turning, l.follows, {}};
                takes.at(*s.clip, s.at, s.mirrored, s.begins);
                steps.push_back(std::move(s));
            }
        if (steps.empty()) throw std::runtime_error("no steps in " + dir + "/walk.txt");
        // How far apart two poses are: 6 cm, or a joint's 20 degrees, count as much as each other.
        counts.assign(n + M::FREE, 0.0f);
        for (size_t c : takes.clips[0].channels) counts[c] = c < n ? degrees[c] / 20 : 1 / 20.0f;
        for (size_t c : {M::PelvisSide, M::PelvisAhead, M::PelvisUp, M::FootSideLeft, M::FootSideRight, M::FootAheadLeft, M::FootAheadRight, M::FootLiftLeft, M::FootLiftRight}) counts[n + c] = 1 / 0.06f;
        // What the arms swing about.
        middle.assign(n + M::FREE, 0.0f);
        for (const Step& s : steps) for (size_t c = 0; c < middle.size(); c++) middle[c] += s.begins[c] / (float) steps.size();
    }

    Walk(const Walk&) = delete;
    Walk& operator=(const Walk&) = delete;

    bool begun() const { return step != nullptr; }
    bool has(size_t channel) const { return counts[channel] != 0; }
    int side() const { return step->side; }                              // the foot whose heel began this step: 0 left, 1 right
    float lifts() const { return step->lifts; }                          // the share of the step until the other foot is off the ground
    float seconds() const { return step->moments / RATE; }               // as it was walked
    float speed() const { return step->speed; }
    float turning() const { return step->turning; }

    // The next step: with this foot, so fast (m/s), turning so much (radians a second). share: where in it he begins; within
    // a step he goes over to another one at the same point of it, and is told where that is.
    float next(int side, float speed, float turning, float share = 0) {
        const float pace = std::max(speed, 0.6f), lifted = step ? step->lifts : 0;
        // The same point of another step: the other foot is as far on its way.
        auto same = [&](const Step& s) { return !step || share <= 0 ? share : share < lifted ? share / lifted * s.lifts : s.lifts + (share - lifted) / (1 - lifted) * (1 - s.lifts); };
        if (step) takes.at(*step->clip, share > 0 ? step->at + share * step->moments : step->at + step->moments, step->mirrored, ends);
        const Step* best = nullptr;
        float least = 1e9f;
        for (const Step& s : steps) {
            if (s.side != side || &s == step) continue;
            const float v = std::log(s.speed / pace) / 0.16f, w = (s.turning - turning) / 0.38f;
            // (the faster he goes the shorter he is on both feet; a step that is nearly a leap does not go with a stroll)
            const float both = (s.lifts - std::min(std::max(0.42f - 0.20f * pace, 0.08f), 0.30f)) / 0.09f;
            float far = v * v + w * w + 0.5f * both * both;
            for (size_t k = 0; k < WAS; k++) if (was[k] == &s) far += 2.5f * (float) (WAS - k) / WAS;       // not the same one again so soon
            if (far >= least) continue;
            if (step && !(share <= 0 && step->follows && &s == step + 2)) {
                if (share > 0) takes.at(*s.clip, s.at + same(s) * s.moments, s.mirrored, ahead);
                const Frame& there = share > 0 ? ahead : s.begins;
                float apart = 0;
                for (size_t c = 0; c < counts.size(); c++) if (counts[c] != 0) { const float d = (there[c] - ends[c]) * counts[c]; apart += d * d; }
                far += 0.35f * apart;
            }
            if (far < least) { least = far; best = &s; }
        }
        carry.meets();
        share = same(*best);
        for (size_t k = WAS - 1; k > 0; k--) was[k] = was[k - 1];
        was[0] = step = best;
        return share;
    }

    // The pose at a share of the step; larger: how long his strides are beside the recorded one's. The feet and hips as the
    // path goes on under him. seconds: since the last picture.
    const Frame& pose(float share, float larger, float seconds) {
        const float at = step->at + share * step->moments;
        takes.at(*step->clip, at, step->mirrored, now);
        takes.at(*step->clip, at + 1, step->mirrored, ahead);
        const float swing = std::pow(larger, 0.75f), sink = std::pow(larger, 1.3f), roll = std::pow(larger, larger > 1 ? 0.25f : 0.5f);
        auto sized = [&](Frame& f) {
            for (size_t c = 0; c < n; c++) if (takes.arms[c]) f[c] = middle[c] + (f[c] - middle[c]) * swing;
            for (size_t c : {M::FootAheadLeft, M::FootAheadRight, M::PelvisAhead}) f[n + c] *= larger;
            for (size_t c : {M::PelvisTurn, M::PelvisLean}) f[n + c] *= swing;
            for (size_t c : {M::FootPitchLeft, M::FootPitchRight}) f[n + c] *= roll;
            f[n + M::PelvisUp] *= sink;
        };
        sized(now); sized(ahead);
        carry.over(now, ahead, 1 / RATE, seconds, 17);
        return now;
    }

    // He has stood in between: there is nothing to go on from.
    void forget() { step = nullptr; carry.forget(); }

private:
    static constexpr size_t WAS = 8;
    struct Step {
        const M::Clip* clip;
        float at, moments, lifts;
        int side;
        bool mirrored;
        float speed, turning;
        bool follows;                                                    // the next one in the list came after it
        Frame begins;
    };
    size_t n;
    BodyMoves takes;
    std::vector<Step> steps;
    const Step* step = nullptr;
    const Step* was[WAS] = {};
    std::vector<float> counts;
    Frame middle, now, ahead, ends;
    Carry carry;
};

} // namespace avatar
