// The body's movements, keyed by hand in Blender (tools/body/moves.py, README "Hareketler"): curves of the body's own
// controls and of the pelvis, the head and the feet, read from moves.txt and moves.u8 in the folder of the body's files.
// body_motion.h plays them.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace avatar {

struct BodyMoves {
    // What a movement may turn besides the controls: metres and degrees. A Frame holds the controls first, then these.
    enum Free { PelvisSide, PelvisAhead, PelvisUp, PelvisTurn, PelvisLean, PelvisBend, HeadTurn, HeadNod, HeadTilt,
                FootPitchLeft, FootPitchRight, FootLiftLeft, FootLiftRight, FREE };
    static constexpr const char* NAMES[FREE] = {"pelvisSide", "pelvisAhead", "pelvisUp", "pelvisTurn", "pelvisLean", "pelvisBend", "headTurn", "headNod",
                                                "headTilt", "footPitchLeft", "footPitchRight", "footLiftLeft", "footLiftRight"};
    using Frame = std::vector<float>;
    enum class Kind { Loop, Step, Jump, Once };
    struct Clip {
        std::string name;
        Kind kind = Kind::Once;
        float seconds = 1;
        size_t moments = 0, start = 0;
        std::vector<float> marks;
        std::vector<size_t> channels;                                    // places in a Frame
    };
    std::vector<Clip> clips;
    std::vector<std::string> gestures;                                   // the clips laid over the rest, by name
    size_t controls = 0;

    void read(const std::string& dir, const std::vector<std::string>& names) {
        controls = names.size();
        sort(names);
        std::ifstream text(dir + "/moves.txt");
        if (!text) throw std::runtime_error("cannot read " + dir + "/moves.txt");
        std::string line;
        size_t total = 0;
        while (std::getline(text, line)) {
            std::istringstream in(line);
            std::string word;
            if (!(in >> word) || word != "clip") continue;
            Clip c;
            size_t marks = 0;
            in >> c.name >> word >> c.seconds >> c.moments >> c.start >> marks;
            c.kind = word == "loop" ? Kind::Loop : word == "step" ? Kind::Step : word == "jump" ? Kind::Jump : Kind::Once;
            c.marks.resize(marks);
            for (float& m : c.marks) in >> m;
            while (in >> word) {
                size_t k = 0;
                while (k < names.size() + FREE && word != (k < names.size() ? names[k] : std::string(NAMES[k - names.size()]))) k++;
                if (k == names.size() + FREE) throw std::runtime_error("the body has no control " + word + " (movement " + c.name + ")");
                c.channels.push_back(k);
            }
            if (c.moments < 2 || c.channels.empty()) throw std::runtime_error("the movement " + c.name + " is empty");
            total = std::max(total, c.start + c.moments * c.channels.size());
            if (c.kind == Kind::Once) gestures.push_back(c.name);
            clips.push_back(c);
        }
        values.resize(total);
        std::ifstream data(dir + "/moves.u8", std::ios::binary);
        if (!data.read((char*) values.data(), (std::streamsize) (total * sizeof(float)))) throw std::runtime_error("cannot read " + dir + "/moves.u8");
    }

    const Clip& clip(const std::string& name) const {
        for (const Clip& c : clips) if (c.name == name) return c;
        throw std::runtime_error("no movement " + name);
    }

    // Lays a clip at a time (seconds; a step: its share) over a frame. An arm's channels are given over to it by `much`
    // when `takes`, everything else is added to what is there.
    void lay(const Clip& c, float at, float much, bool takes, Frame& to) const {
        if (much <= 0) return;
        const bool round = c.kind == Kind::Loop || c.kind == Kind::Step;
        float place = at / c.seconds * (float) (round ? c.moments : c.moments - 1);
        if (round) { place = std::fmod(place, (float) c.moments); if (place < 0) place += (float) c.moments; }
        else place = std::min(std::max(place, 0.0f), (float) (c.moments - 1));
        const size_t a = std::min((size_t) place, c.moments - 1), b = a + 1 < c.moments ? a + 1 : round ? 0 : a;
        const float t = place - (float) a;
        const float *from = values.data() + c.start + a * c.channels.size(), *next = values.data() + c.start + b * c.channels.size();
        for (size_t i = 0; i < c.channels.size(); i++) {
            const size_t k = c.channels[i];
            const float v = from[i] + (next[i] - from[i]) * t;
            to[k] = takes && k < controls && arms[k] ? to[k] + (v - to[k]) * much : to[k] + v * much;
        }
    }

    // Which controls are an arm's or a hand's (`arms`), and which only a finger's; which side: 0 left, 1 right.
    std::vector<uint8_t> arms, digits, sides;

private:
    std::vector<float> values;

    void sort(const std::vector<std::string>& names) {
        for (const std::string& n : names) {
            auto starts = [&](std::initializer_list<const char*> with) { for (const char* w : with) if (n.rfind(w, 0) == 0) return true; return false; };
            const bool digit = starts({"index", "middle", "ring", "little", "thumb"});
            digits.push_back(digit);
            arms.push_back(digit || starts({"shoulder", "arm", "elbow", "forearm", "wrist"}));
            sides.push_back(n.size() > 5 && n.compare(n.size() - 5, 5, "Right") == 0);
        }
    }
};

} // namespace avatar
