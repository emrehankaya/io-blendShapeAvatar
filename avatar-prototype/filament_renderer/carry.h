// Going over from one recording into another (walk.h, standing.h): what the two poses differ by where they meet, and how fast that
// was changing, dies away like a door closing, while the new one plays as it is.
#pragma once

#include <cmath>
#include <vector>

namespace avatar {

class Carry {
public:
    using Frame = std::vector<float>;

    // From the next picture on another recording plays.
    void meets() { met = !shown.empty(); }
    void forget() { met = false; shown.clear(); moved.clear(); off.clear(); fast.clear(); }

    // pose: the recording now, changed into what is shown; ahead: the same recording `step` seconds later. seconds: since the last
    // picture. stiff: half of a difference is gone after 1.7 / stiff seconds.
    void over(Frame& pose, const Frame& ahead, float step, float seconds, float stiff) {
        if (off.size() != pose.size()) { off.assign(pose.size(), 0.0f); fast = off; moved = off; }
        const float keeps = std::exp(-stiff * seconds);
        const bool before = shown.size() == pose.size();
        for (size_t c = 0; c < pose.size(); c++) {
            if (met && before) { off[c] = shown[c] - pose[c]; fast[c] = seconds > 0 ? moved[c] - (ahead[c] - pose[c]) / step : 0; }
            const float j = fast[c] + off[c] * stiff;
            off[c] = keeps * (off[c] + j * seconds);
            fast[c] = keeps * (fast[c] - j * stiff * seconds);
            pose[c] += off[c];
            if (before && seconds > 0) moved[c] = (pose[c] - shown[c]) / seconds;
        }
        met = false;
        shown = pose;
    }

private:
    bool met = false;
    Frame off, fast, shown, moved;
};

} // namespace avatar
