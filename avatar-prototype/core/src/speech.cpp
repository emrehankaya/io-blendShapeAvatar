// Speech clip -> blendshape weights per video frame. See avatar_core_speech.h.
//
// Each part follows the code it stands in for, so the two can be compared number by number:
//   mel spectrogram   the main app's MelSpectromConverter.swift (copied to ios-capture/Sources/Audio)
//   framing           AudioProcessor.chunkMelForFPS
//   the network       the Core ML model, step by step (tools/export_speech_model.py)
//   shaping           ios-capture/Sources/SpeechDriver.swift as it was before it called this code
#include "avatar_core_speech.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "pack.h"

using std::string;
using std::vector;

namespace {

const double PI = 3.14159265358979323846;

double since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

int fail(char* error, size_t error_size, const string& message) {
    if (error && error_size > 0) {
        std::strncpy(error, message.c_str(), error_size - 1);
        error[error_size - 1] = '\0';
    }
    return 1;
}

string read_text(const string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// ---------------------------------------------------------------------------------- WAV file

struct Wav {
    vector<float> samples;      // one channel
    double rate = 0;
};

Wav read_wav(const string& path) {
    string bytes = read_text(path);
    const auto* d = reinterpret_cast<const uint8_t*>(bytes.data());
    size_t n = bytes.size();
    auto u16 = [&](size_t at) { return uint32_t(d[at]) | uint32_t(d[at + 1]) << 8; };
    auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
    if (n < 12 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WAVE", 4) != 0) throw std::runtime_error("not a WAV file: " + path);
    uint32_t format = 0, channels = 0, rate = 0, bits = 0;
    size_t data_at = 0, data_size = 0;
    for (size_t at = 12; at + 8 <= n;) {
        size_t size = u32(at + 4), body = at + 8;
        if (std::memcmp(d + at, "fmt ", 4) == 0 && body + 16 <= n) {
            format = u16(body);
            channels = u16(body + 2);
            rate = u32(body + 4);
            bits = u16(body + 14);
            if (format == 0xFFFE && size >= 26 && body + 26 <= n) format = u16(body + 24);     // "extensible": the real format follows
        } else if (std::memcmp(d + at, "data", 4) == 0) {
            data_at = body;
            data_size = std::min(size, n - body);
            break;
        }
        at = body + size + (size & 1);
    }
    bool is_float = format == 3 && bits == 32;
    bool is_pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    if (!data_at || channels == 0 || rate == 0 || !(is_float || is_pcm)) throw std::runtime_error("unsupported WAV (need PCM or 32-bit float): " + path);
    size_t width = bits / 8, frames = data_size / (width * channels);
    Wav out;
    out.rate = rate;
    out.samples.resize(frames);
    for (size_t f = 0; f < frames; ++f) {
        double sum = 0;
        for (uint32_t c = 0; c < channels; ++c) {
            const uint8_t* p = d + data_at + (f * channels + c) * width;
            if (is_float) {
                float v;
                std::memcpy(&v, p, 4);
                sum += v;
            } else if (bits == 8) {
                sum += (double(p[0]) - 128) / 128;
            } else if (bits == 16) {
                sum += double(int16_t(uint16_t(p[0]) | uint16_t(p[1]) << 8)) / 32768;
            } else if (bits == 24) {
                int32_t v = int32_t(uint32_t(p[0]) << 8 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 24) >> 8;
                sum += double(v) / 8388608;
            } else {
                sum += double(int32_t(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24)) / 2147483648.0;
            }
        }
        out.samples[f] = float(sum / channels);
    }
    return out;
}

// To 16 kHz with a windowed sinc (16 zero crossings each side). The iPhone app leaves this to the
// system's converter, so clips that are not 16 kHz already will not match it sample for sample.
vector<double> to_16k(const float* x, size_t n, double rate) {
    const double target = 16000;
    if (std::abs(rate - target) < 1e-6) return vector<double>(x, x + n);
    double ratio = target / rate, cutoff = std::min(1.0, ratio), half = 16 / cutoff;
    size_t count = size_t(std::floor(double(n) * ratio));
    vector<double> out(count);
    for (size_t i = 0; i < count; ++i) {
        double at = double(i) / ratio, sum = 0;
        long first = long(std::ceil(at - half)), last = long(std::floor(at + half));
        for (long j = std::max(0L, first); j <= std::min(long(n) - 1, last); ++j) {
            double t = double(j) - at, s = cutoff * t;
            double sinc = std::abs(s) < 1e-12 ? 1.0 : std::sin(PI * s) / (PI * s);
            sum += x[j] * cutoff * sinc * (0.5 + 0.5 * std::cos(PI * t / half));
        }
        out[i] = sum;
    }
    return out;
}

// --------------------------------------------------------------------------- mel spectrogram

struct MelConfig {
    double sample_rate = 16000;
    int n_fft = 800, hop = 200, mels = 80;
    double f_min = 55, f_max = 7600, preemphasis = 0.97;
    double min_level_db = -100, ref_level_db = 20, max_abs = 7.5;
};

// A plain discrete Fourier transform for any length whose factors are small (800 = 2^5 * 5^2).
struct Fourier {
    int n;
    vector<int> factors;
    vector<std::complex<double>> turn;      // turn[j] = e^(-2 pi i j / n)

    explicit Fourier(int size) : n(size), turn(size_t(size)) {
        for (int j = 0; j < n; ++j) turn[size_t(j)] = std::polar(1.0, -2 * PI * j / n);
        int rest = n;
        for (int p = 2; rest > 1; ++p)
            while (rest % p == 0) {
                factors.push_back(p);
                rest /= p;
            }
    }

    void run(const std::complex<double>* in, std::complex<double>* out) const { work(in, out, n, 1, 0); }

  private:
    void work(const std::complex<double>* in, std::complex<double>* out, int size, int stride, size_t level) const {
        int p = factors[level], m = size / p;
        if (m == 1) {
            for (int q = 0; q < p; ++q) out[q] = in[q * stride];
        } else {
            for (int q = 0; q < p; ++q) work(in + q * stride, out + q * m, m, stride * p, level + 1);
        }
        int step = n / size;        // e^(-2 pi i x / size) = turn[x * step]
        std::complex<double> part[16];
        vector<std::complex<double>> many;
        std::complex<double>* t = part;
        if (p > 16) {
            many.resize(size_t(p));
            t = many.data();
        }
        for (int k = 0; k < m; ++k) {
            for (int q = 0; q < p; ++q) t[q] = out[q * m + k];
            for (int r = 0; r < p; ++r) {
                int index = k + r * m;
                std::complex<double> sum = t[0];
                for (int q = 1; q < p; ++q) sum += t[q] * turn[size_t((long(q) * index) % size * step)];
                out[index] = sum;
            }
        }
    }
};

// Slaney-style mel filter bank, in single precision like the Swift code.
vector<double> mel_basis(const MelConfig& c) {
    const float f_sp = 200.0f / 3.0f, min_log_hz = 1000.0f, min_log_mel = min_log_hz / f_sp, log_step = float(std::log(6.4)) / 27.0f;
    auto hz_to_mel = [&](float f) { return f >= min_log_hz ? min_log_mel + std::log(f / min_log_hz) / log_step : f / f_sp; };
    auto mel_to_hz = [&](float m) { return m >= min_log_mel ? min_log_hz * std::exp(log_step * (m - min_log_mel)) : f_sp * m; };
    int points = c.mels + 2, bins = c.n_fft / 2 + 1;
    float lo = hz_to_mel(float(c.f_min)), hi = hz_to_mel(float(c.f_max));
    vector<float> edge(static_cast<size_t>(points));
    for (int i = 0; i < points; ++i) edge[size_t(i)] = mel_to_hz(lo + (float(i) * (hi - lo) / float(points - 1)));
    vector<double> basis(size_t(c.mels) * size_t(bins));
    for (int i = 0; i < c.mels; ++i) {
        float below = edge[size_t(i + 1)] - edge[size_t(i)], above = edge[size_t(i + 2)] - edge[size_t(i + 1)];
        float scale = 2.0f / (edge[size_t(i + 2)] - edge[size_t(i)]);
        for (int j = 0; j < bins; ++j) {
            float freq = float(j) * float(c.sample_rate) / float(c.n_fft);
            float weight = std::max(0.0f, std::min((freq - edge[size_t(i)]) / below, (edge[size_t(i + 2)] - freq) / above));
            basis[size_t(i) * size_t(bins) + size_t(j)] = double(weight * scale);
        }
    }
    return basis;
}

// mel[band * frames + frame], values in -7.5..7.5.
vector<double> mel_spectrogram(const vector<double>& audio, const MelConfig& c, int& frames) {
    int n = c.n_fft, bins = n / 2 + 1;
    frames = 1 + int(audio.size() / size_t(c.hop));
    // Pre-emphasis, then half a window of silence on both sides.
    vector<double> padded(audio.size() + size_t(n), 0.0);
    for (size_t i = 0; i < audio.size(); ++i) padded[size_t(n / 2) + i] = audio[i] - (i ? c.preemphasis * audio[i - 1] : 0.0);
    vector<double> window(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) window[size_t(i)] = double(0.5f * (1.0f - std::cos(float(2 * PI * i / n))));     // Hann, single precision as in the app
    Fourier fourier(n);
    vector<std::complex<double>> in(static_cast<size_t>(n)), out(static_cast<size_t>(n));
    vector<double> magnitude(size_t(bins) * size_t(frames));
    for (int f = 0; f < frames; ++f) {
        const double* at = padded.data() + size_t(f) * size_t(c.hop);
        for (int i = 0; i < n; ++i) in[size_t(i)] = at[i] * window[size_t(i)];
        fourier.run(in.data(), out.data());
        for (int j = 0; j < bins; ++j) magnitude[size_t(j) * size_t(frames) + size_t(f)] = std::abs(out[size_t(j)]);
    }
    vector<double> basis = mel_basis(c), mel(size_t(c.mels) * size_t(frames), 0.0);
    for (int i = 0; i < c.mels; ++i) {
        double* row = mel.data() + size_t(i) * size_t(frames);
        for (int j = 0; j < bins; ++j) {
            double w = basis[size_t(i) * size_t(bins) + size_t(j)];
            if (w == 0) continue;
            const double* m = magnitude.data() + size_t(j) * size_t(frames);
            for (int f = 0; f < frames; ++f) row[f] += w * m[f];
        }
    }
    // Decibels, then to -max_abs..max_abs.
    double floor_level = std::exp(c.min_level_db / 20.0 * std::log(10.0));
    for (double& v : mel) {
        double db = 20.0 * std::log10(std::max(floor_level, v)) - c.ref_level_db;
        double scaled = (db - c.min_level_db) * (-1.0 / c.min_level_db) * (2.0 * c.max_abs) - c.max_abs;
        v = std::min(std::max(scaled, -c.max_abs), c.max_abs);
    }
    return mel;
}

// ------------------------------------------------------------------------------- the network

struct Step {
    enum Kind { Conv, Relu, Sigmoid, Flatten, Scale, Shift, Linear } kind = Relu;
    int stride_h = 1, stride_w = 1, out = 0, in = 0, kh = 0, kw = 0;
    bool same = false;
    vector<float> w, b;
};

// Sum of products in eight separate running sums: fast, and the same order on every machine.
float dot(const float* a, const float* b, int n) {
    float s[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    int k = 0;
    for (; k + 8 <= n; k += 8)
        for (int j = 0; j < 8; ++j) s[j] += a[k + j] * b[k + j];
    float tail = 0;
    for (; k < n; ++k) tail += a[k] * b[k];
    return ((s[0] + s[4]) + (s[1] + s[5])) + ((s[2] + s[6]) + (s[3] + s[7])) + tail;
}

struct Tensor {
    int c = 0, h = 0, w = 0;
    vector<float> v;        // [c][h][w]
};

} // namespace

struct avc_speech_model {
    vector<Step> steps;
    vector<string> names;
    int width = 0;

    // One 80 x 16 window (mel[band][time]) -> width values. `a`, `b` and `cols` are scratch space.
    void run(const float* window, float* out, Tensor& a, Tensor& b, vector<float>& cols) const {
        a.c = 1; a.h = 80; a.w = 16;
        a.v.assign(window, window + 80 * 16);
        for (const Step& s : steps) {
            switch (s.kind) {
            case Step::Conv: {
                int oh, ow, top = 0, left = 0;
                if (s.same) {
                    oh = (a.h + s.stride_h - 1) / s.stride_h;
                    ow = (a.w + s.stride_w - 1) / s.stride_w;
                    top = std::max((oh - 1) * s.stride_h + s.kh - a.h, 0) / 2;
                    left = std::max((ow - 1) * s.stride_w + s.kw - a.w, 0) / 2;
                } else {
                    oh = (a.h - s.kh) / s.stride_h + 1;
                    ow = (a.w - s.kw) / s.stride_w + 1;
                }
                int k = s.in * s.kh * s.kw, pixels = oh * ow;
                cols.assign(size_t(pixels) * size_t(k), 0.0f);
                for (int r = 0; r < oh; ++r)
                    for (int q = 0; q < ow; ++q) {
                        float* col = cols.data() + size_t(r * ow + q) * size_t(k);
                        for (int ch = 0; ch < s.in; ++ch)
                            for (int i = 0; i < s.kh; ++i) {
                                int y = r * s.stride_h + i - top;
                                if (y < 0 || y >= a.h) continue;
                                for (int j = 0; j < s.kw; ++j) {
                                    int x = q * s.stride_w + j - left;
                                    if (x < 0 || x >= a.w) continue;
                                    col[(ch * s.kh + i) * s.kw + j] = a.v[size_t((ch * a.h + y) * a.w + x)];
                                }
                            }
                    }
                b.c = s.out; b.h = oh; b.w = ow;
                b.v.resize(size_t(s.out) * size_t(pixels));
                for (int o = 0; o < s.out; ++o) {
                    const float* weight = s.w.data() + size_t(o) * size_t(k);
                    for (int p = 0; p < pixels; ++p) b.v[size_t(o * pixels + p)] = s.b[size_t(o)] + dot(weight, cols.data() + size_t(p) * size_t(k), k);
                }
                std::swap(a, b);
                break;
            }
            case Step::Relu:
                for (float& x : a.v) x = std::max(x, 0.0f);
                break;
            case Step::Sigmoid:
                for (float& x : a.v) x = 1.0f / (1.0f + std::exp(-x));
                break;
            case Step::Flatten:
                a.c = a.c * a.h * a.w;
                a.h = a.w = 1;
                break;
            case Step::Scale:
            case Step::Shift: {
                int per = a.h * a.w;
                for (int ch = 0; ch < a.c; ++ch) {
                    float value = s.w.size() == 1 ? s.w[0] : s.w[size_t(ch)];
                    for (int p = 0; p < per; ++p) {
                        float& x = a.v[size_t(ch * per + p)];
                        x = s.kind == Step::Scale ? x * value : x + value;
                    }
                }
                break;
            }
            case Step::Linear:
                b.c = s.out; b.h = b.w = 1;
                b.v.resize(size_t(s.out));
                for (int o = 0; o < s.out; ++o) b.v[size_t(o)] = s.b[size_t(o)] + dot(s.w.data() + size_t(o) * size_t(s.in), a.v.data(), s.in);
                std::swap(a, b);
                break;
            }
        }
        std::copy(a.v.begin(), a.v.begin() + width, out);
    }
};

namespace {

vector<string> lines_of(const string& text) {
    vector<string> out;
    std::stringstream s(text);
    for (string line; std::getline(s, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

string text_of(const avc::Array& a) { return string(reinterpret_cast<const char*>(a.u8()), a.count()); }

avc_speech_model* load_model(const string& path) {
    avc::Pack pack = avc::read_pack(path);
    auto model = std::make_unique<avc_speech_model>();
    model->names = lines_of(text_of(pack.at("names")));
    vector<string> program = lines_of(text_of(pack.at("program")));
    int channels = 1, height = 80, width = 16;      // the shape going into each step, to catch a pack that does not fit
    bool flat = false;
    for (size_t i = 0; i < program.size(); ++i) {
        std::stringstream line(program[i]);
        string kind;
        line >> kind;
        Step s;
        string id = "s" + std::to_string(i);
        auto weights = [&](const string& name) {
            const avc::Array& a = pack.at(name);
            return vector<float>(a.f32(), a.f32() + a.count());
        };
        if (kind == "conv") {
            string padding;
            line >> s.stride_h >> s.stride_w >> padding;
            const avc::Array& w = pack.at(id + "_w");
            if (flat || w.shape.size() != 4 || int(w.shape[1]) != channels || s.stride_h < 1 || s.stride_w < 1) throw std::runtime_error("speech model: step " + id + " does not fit");
            s.kind = Step::Conv;
            s.same = padding == "same";
            s.out = int(w.shape[0]); s.in = int(w.shape[1]); s.kh = int(w.shape[2]); s.kw = int(w.shape[3]);
            s.w = weights(id + "_w");
            s.b = weights(id + "_b");
            if (int(s.b.size()) != s.out) throw std::runtime_error("speech model: step " + id + " does not fit");
            height = s.same ? (height + s.stride_h - 1) / s.stride_h : (height - s.kh) / s.stride_h + 1;
            width = s.same ? (width + s.stride_w - 1) / s.stride_w : (width - s.kw) / s.stride_w + 1;
            if (height < 1 || width < 1) throw std::runtime_error("speech model: step " + id + " leaves nothing");
            channels = s.out;
        } else if (kind == "linear") {
            const avc::Array& w = pack.at(id + "_w");
            if (!flat || w.shape.size() != 2 || int(w.shape[1]) != channels) throw std::runtime_error("speech model: step " + id + " does not fit");
            s.kind = Step::Linear;
            s.out = int(w.shape[0]); s.in = int(w.shape[1]);
            s.w = weights(id + "_w");
            s.b = weights(id + "_b");
            if (int(s.b.size()) != s.out) throw std::runtime_error("speech model: step " + id + " does not fit");
            channels = s.out;
        } else if (kind == "scale" || kind == "shift") {
            s.kind = kind == "scale" ? Step::Scale : Step::Shift;
            s.w = weights(id + "_w");
            if (s.w.size() != 1 && int(s.w.size()) != channels) throw std::runtime_error("speech model: step " + id + " does not fit");
        } else if (kind == "flatten") {
            s.kind = Step::Flatten;
            channels *= height * width;
            height = width = 1;
            flat = true;
        } else if (kind == "relu") {
            s.kind = Step::Relu;
        } else if (kind == "sigmoid") {
            s.kind = Step::Sigmoid;
        } else {
            throw std::runtime_error("speech model: unknown step '" + kind + "'");
        }
        model->steps.push_back(std::move(s));
    }
    model->width = channels * height * width;
    if (int(model->names.size()) < model->width) throw std::runtime_error("speech model: fewer names than outputs");
    model->names.resize(size_t(model->width));
    return model.release();
}

// {"closures": [{"t0": 4.195, "t1": 4.235, ...}, ...]}: the t0/t1 pairs, in order.
void read_closures(const string& path, vector<double>& t0, vector<double>& t1) {
    string text = read_text(path);
    size_t at = text.find("\"closures\"");
    auto number_after = [&](const string& key, size_t from, double& value) -> size_t {
        size_t k = text.find(key, from);
        if (k == string::npos) return string::npos;
        size_t colon = text.find(':', k + key.size());
        if (colon == string::npos) return string::npos;
        char* end = nullptr;
        value = std::strtod(text.c_str() + colon + 1, &end);
        return size_t(end - text.c_str());
    };
    while (at != string::npos) {
        double a = 0, b = 0;
        size_t after = number_after("\"t0\"", at, a);
        if (after == string::npos) break;
        at = number_after("\"t1\"", after, b);
        if (at == string::npos) break;
        t0.push_back(a);
        t1.push_back(b);
    }
}

// The model's config file (config/speech_model.txt): settings go into `o`, "map" lines are returned.
struct Config {
    std::map<string, vector<std::pair<string, double>>> maps;      // model output -> (avatar shape or "-", gain)
};

Config read_config(const string& path, avc_speech_options& o) {
    Config config;
    int number = 0;
    for (string line : lines_of(read_text(path))) {
        ++number;
        line = line.substr(0, line.find('#'));
        std::stringstream in(line);
        string key;
        if (!(in >> key)) continue;
        auto bad = [&]() { return std::runtime_error("speech config: cannot read line " + std::to_string(number) + " of " + path + ": " + line); };
        double value = 0;
        if (key == "map") {
            string from, to;
            double weight = 1;
            if (!(in >> from >> to)) throw bad();
            in >> weight;
            config.maps[from].emplace_back(to, weight);
        } else if (!(in >> value)) {
            throw bad();
        } else if (key == "fps") {
            o.fps = value;
        } else if (key == "jaw_opening_mm") {
            o.jaw_opening_mm = value;
        } else if (key == "clamp") {
            o.clamp = value != 0;
        } else if (key == "smooth_ms") {
            o.smooth_ms = value;
        } else {
            throw bad();
        }
    }
    return config;
}

} // namespace

avc_speech_model* avc_speech_model_load(const char* pack_path, char* error, size_t error_size) {
    try {
        return load_model(pack_path);
    } catch (const std::exception& e) {
        fail(error, error_size, e.what());
        return nullptr;
    }
}

void avc_speech_model_free(avc_speech_model* model) { delete model; }

int avc_speech_model_width(const avc_speech_model* model) { return model ? model->width : 0; }

const char* avc_speech_model_name(const avc_speech_model* model, int i) {
    return model && i >= 0 && i < model->width ? model->names[size_t(i)].c_str() : "";
}

void avc_speech_default_options(avc_speech_options* o) {
    o->fps = 30;
    o->jaw_opening_mm = 10;
    o->jaw_mm_per_unit = 32.758;
    o->seal_ratio = 0.8412;
    o->clamp = 1;
    o->smooth_ms = 36;
    o->threads = 0;
    o->config_path = nullptr;
}

int avc_speech_from_samples(const avc_speech_model* model, const float* samples, size_t sample_count, double sample_rate,
                            const double* closure_t0, const double* closure_t1, int closure_count,
                            const char* const* avatar_names, int avatar_count, const avc_speech_options* options,
                            avc_speech_take* out, char* error, size_t error_size) {
    try {
        if (!model || !samples || !out) throw std::runtime_error("speech: missing model, samples or result");
        avc_speech_options o;
        if (options) o = *options; else avc_speech_default_options(&o);
        Config config;
        if (o.config_path && o.config_path[0]) config = read_config(o.config_path, o);
        if (!(o.fps > 0) || !(sample_rate > 0)) throw std::runtime_error("speech: frame rate and sample rate must be positive");
        *out = avc_speech_take{};
        const int width = model->width, window = 16;

        // 1. Mel spectrogram at 16 kHz.
        auto clock = std::chrono::steady_clock::now();
        vector<double> audio = to_16k(samples, sample_count, sample_rate);
        MelConfig mel_config;
        int mel_frames = 0;
        vector<double> mel = mel_spectrogram(audio, mel_config, mel_frames);
        if (mel_frames < window) throw std::runtime_error("speech: the clip is too short (under 0.2 s)");
        // 2. One window of 16 mel frames per video frame; the last one ends where the clip ends.
        vector<int> starts;
        for (int i = 0;; ++i) {
            int start = int(double(i) * (80.0 / o.fps));
            if (start + window > mel_frames) {
                starts.push_back(std::max(0, mel_frames - window));
                break;
            }
            starts.push_back(start);
        }
        int frames = int(starts.size());
        double seconds_mel = since(clock);

        // 3. The network, frame by frame, on a few threads.
        clock = std::chrono::steady_clock::now();
        vector<float> raw(size_t(frames) * size_t(width));
        int workers = o.threads > 0 ? o.threads : int(std::max(1u, std::min(std::thread::hardware_concurrency(), 4u)));
        workers = std::min(workers, frames);
        auto work = [&](int first) {
            Tensor a, b;
            vector<float> cols, input(80 * size_t(window));
            for (int f = first; f < frames; f += workers) {
                for (int m = 0; m < 80; ++m)
                    for (int t = 0; t < window; ++t) input[size_t(m * window + t)] = float(mel[size_t(m) * size_t(mel_frames) + size_t(starts[size_t(f)] + t)]);
                model->run(input.data(), raw.data() + size_t(f) * size_t(width), a, b, cols);
            }
        };
        vector<std::thread> pool;
        for (int k = 1; k < workers; ++k) pool.emplace_back(work, k);
        work(0);
        for (std::thread& t : pool) t.join();
        double seconds_model = since(clock);

        // 4. From the model's outputs to the avatar's shapes: by name, or as the config says.
        std::map<string, int> shape;
        for (int a = 0; a < avatar_count; ++a)
            if (avatar_names && avatar_names[a]) shape.emplace(avatar_names[a], a);
        auto find = [&](const char* name) {
            auto it = shape.find(name);
            return it == shape.end() ? -1 : it->second;
        };
        vector<double> s(size_t(frames) * size_t(std::max(avatar_count, 1)), 0.0);
        auto at = [&](int f, int a) -> double& { return s[size_t(f) * size_t(avatar_count) + size_t(a)]; };
        for (int c = 0; c < width; ++c) {
            const string& name = model->names[size_t(c)];
            vector<std::pair<string, double>> targets = {{name, 1.0}};
            auto listed = config.maps.find(name);
            if (listed != config.maps.end()) targets = listed->second;
            for (const auto& [target, weight] : targets) {
                if (target == "-") continue;
                int a = find(target.c_str());
                if (a < 0) {
                    if (listed != config.maps.end()) throw std::runtime_error("speech config: the avatar has no shape '" + target + "'");
                    continue;       // an output the avatar has no shape for
                }
                for (int f = 0; f < frames; ++f) at(f, a) += weight * double(raw[size_t(f) * size_t(width) + size_t(c)]);
            }
        }
        for (const auto& [name, targets] : config.maps)
            if (std::find(model->names.begin(), model->names.end(), name) == model->names.end())
                throw std::runtime_error("speech config: the model has no output '" + name + "'");

        // 5. Shaping, in the order SpeechDriver.swift did it; from here on only the avatar's names matter.
        int jaw = find("jawOpen");
        double gain = o.jaw_opening_mm / (0.1 * o.jaw_mm_per_unit);
        if (jaw >= 0)
            for (int f = 0; f < frames; ++f) at(f, jaw) *= gain;
        if (o.clamp)
            for (double& v : s) v = std::min(std::max(v, 0.0), 1.0);
        if (o.smooth_ms > 0) {
            double keep = std::exp(-(1000.0 / o.fps) / o.smooth_ms);
            for (int f = 1; f < frames; ++f)
                for (int a = 0; a < avatar_count; ++a) at(f, a) = keep * at(f - 1, a) + (1 - keep) * at(f, a);
        }
        int used_closures = 0;
        if (closure_count > 0 && closure_t0 && closure_t1 && jaw >= 0) {
            used_closures = closure_count;
            vector<double> env(size_t(frames), 0.0);
            const double attack = 0.07, release = 0.05;
            for (int k = 0; k < closure_count; ++k) {
                for (int f = 0; f < frames; ++f) {
                    double t = (f + 0.5) / o.fps;
                    double up = std::min(std::max((t - (closure_t0[k] - attack)) / attack, 0.0), 1.0);
                    double down = std::min(std::max(((closure_t1[k] + release) - t) / release, 0.0), 1.0);
                    double e = std::min(up, down);
                    e = e * e * (3 - 2 * e);
                    env[size_t(f)] = std::max(env[size_t(f)], e);
                }
                int mid = std::min(std::max(int((closure_t0[k] + closure_t1[k]) / 2 * o.fps), 0), frames - 1);
                env[size_t(mid)] = 1;       // at least one frame fully shut
            }
            const char* openers[] = {"mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper"};
            int close = find("mouthClose"), press[2] = {find("mouthPressLeft"), find("mouthPressRight")};
            for (int f = 0; f < frames; ++f) {
                double e = env[size_t(f)];
                if (!(e > 0)) continue;
                for (const char* name : openers) {
                    int i = find(name);
                    if (i >= 0) at(f, i) *= 1 - e;
                }
                double lifted = at(f, jaw) * (1 - 0.5 * e);     // the jaw comes up part of the way...
                at(f, jaw) = lifted;
                if (close >= 0) at(f, close) = std::max(at(f, close), e * o.seal_ratio * lifted);       // ...and the lips cover the rest
                for (int i : press)
                    if (i >= 0) at(f, i) = std::max(at(f, i), 0.2 * e);
            }
        }

        // 6. Results.
        out->frame_count = frames;
        out->model_width = width;
        out->avatar_width = avatar_count;
        out->mel_frames = mel_frames;
        out->jaw_gain = gain;
        out->closure_count = used_closures;
        out->sample_count = int(audio.size());
        out->seconds_mel = seconds_mel;
        out->seconds_model = seconds_model;
        out->model_scores = new float[raw.size()];
        std::copy(raw.begin(), raw.end(), out->model_scores);
        out->mel = new float[mel.size()];
        for (size_t i = 0; i < mel.size(); ++i) out->mel[i] = float(mel[i]);
        out->avatar_frames = new float[s.size()];
        for (size_t i = 0; i < s.size(); ++i) out->avatar_frames[i] = float(s[i]);
        return 0;
    } catch (const std::exception& e) {
        return fail(error, error_size, e.what());
    }
}

int avc_speech_from_wav(const avc_speech_model* model, const char* wav_path, const char* closures_json_path,
                        const char* avatar_names_path, const avc_speech_options* options,
                        avc_speech_take* out, char* error, size_t error_size) {
    try {
        Wav wav = read_wav(wav_path);
        vector<double> t0, t1;
        if (closures_json_path && closures_json_path[0]) read_closures(closures_json_path, t0, t1);
        vector<string> names = lines_of(read_text(avatar_names_path));
        vector<const char*> pointers;
        for (const string& n : names) pointers.push_back(n.c_str());
        return avc_speech_from_samples(model, wav.samples.data(), wav.samples.size(), wav.rate, t0.data(), t1.data(), int(t0.size()),
                                       pointers.data(), int(pointers.size()), options, out, error, error_size);
    } catch (const std::exception& e) {
        return fail(error, error_size, e.what());
    }
}

void avc_speech_take_free(avc_speech_take* take) {
    if (!take) return;
    delete[] take->model_scores;
    delete[] take->avatar_frames;
    delete[] take->mel;
    *take = avc_speech_take{};
}

int avc_wav_read(const char* wav_path, float** samples, size_t* sample_count, double* sample_rate, char* error, size_t error_size) {
    try {
        Wav wav = read_wav(wav_path);
        *samples = new float[std::max<size_t>(wav.samples.size(), 1)];
        std::copy(wav.samples.begin(), wav.samples.end(), *samples);
        *sample_count = wav.samples.size();
        *sample_rate = wav.rate;
        return 0;
    } catch (const std::exception& e) {
        return fail(error, error_size, e.what());
    }
}

void avc_wav_free(float* samples) { delete[] samples; }
