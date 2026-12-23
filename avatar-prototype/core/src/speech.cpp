// Speech clip -> blendshape weights per video frame. See avatar_core_speech.h.
//
// Each part follows the code it stands in for, so the two can be compared number by number:
//   mel spectrogram   the main app's MelSpectromConverter.swift (copied to ios-capture/Sources/Audio)
//   framing           AudioProcessor.chunkMelForFPS
//   the network       the Core ML model, step by step (tools/export_speech_model.py); a causal one (Causal, below)
//                     follows its maker's numpy code (tcn_numpy.py, stream_numpy.py; README, "Yeni konuşma modeli: tcb3")
//   shaping           ios-capture/Sources/SpeechDriver.swift as it was before it called this code
#include "avatar_core_speech.h"

#include <algorithm>
#include <climits>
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
#include "caught.h"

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

// One mel frame at a time: the same sums in the same order whether a whole clip is processed or a
// stream, piece by piece, so the two give the same numbers.
struct MelMaker {
    MelConfig c;
    int bins;
    vector<double> window, basis, magnitude;
    Fourier fourier;
    vector<std::complex<double>> in, out;
    double floor_level;

    explicit MelMaker(const MelConfig& config)
        : c(config), bins(config.n_fft / 2 + 1), window(static_cast<size_t>(config.n_fft)), basis(mel_basis(config)),
          magnitude(static_cast<size_t>(config.n_fft / 2 + 1)), fourier(config.n_fft), in(static_cast<size_t>(config.n_fft)),
          out(static_cast<size_t>(config.n_fft)), floor_level(std::exp(config.min_level_db / 20.0 * std::log(10.0))) {
        for (int i = 0; i < c.n_fft; ++i) window[size_t(i)] = double(0.5f * (1.0f - std::cos(float(2 * PI * i / c.n_fft))));     // Hann, single precision as in the app
    }

    // at: n_fft pre-emphasised samples (silence where the clip has none). mel: c.mels values in -max_abs..max_abs.
    void frame(const double* at, double* mel) {
        for (int i = 0; i < c.n_fft; ++i) in[size_t(i)] = at[i] * window[size_t(i)];
        fourier.run(in.data(), out.data());
        for (int j = 0; j < bins; ++j) magnitude[size_t(j)] = std::abs(out[size_t(j)]);
        for (int i = 0; i < c.mels; ++i) {
            double sum = 0;
            for (int j = 0; j < bins; ++j) {
                double w = basis[size_t(i) * size_t(bins) + size_t(j)];
                if (w == 0) continue;
                sum += w * magnitude[size_t(j)];
            }
            // Decibels, then to -max_abs..max_abs.
            double db = 20.0 * std::log10(std::max(floor_level, sum)) - c.ref_level_db;
            double scaled = (db - c.min_level_db) * (-1.0 / c.min_level_db) * (2.0 * c.max_abs) - c.max_abs;
            mel[i] = std::min(std::max(scaled, -c.max_abs), c.max_abs);
        }
    }
};

// mel[band * frames + frame], values in -7.5..7.5.
vector<double> mel_spectrogram(const vector<double>& audio, const MelConfig& c, int& frames) {
    int n = c.n_fft;
    frames = 1 + int(audio.size() / size_t(c.hop));
    // Pre-emphasis, then half a window of silence on both sides.
    vector<double> padded(audio.size() + size_t(n), 0.0);
    for (size_t i = 0; i < audio.size(); ++i) padded[size_t(n / 2) + i] = audio[i] - (i ? c.preemphasis * audio[i - 1] : 0.0);
    MelMaker maker(c);
    vector<double> mel(size_t(c.mels) * size_t(frames)), one(static_cast<size_t>(c.mels));
    for (int f = 0; f < frames; ++f) {
        maker.frame(padded.data() + size_t(f) * size_t(c.hop), one.data());
        for (int i = 0; i < c.mels; ++i) mel[size_t(i) * size_t(frames) + size_t(f)] = one[size_t(i)];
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

// One step of a causal network: it looks at the mel frame that has just come and at what it kept of the ones before.
struct CausalStep {
    enum Kind { Conv, Gelu, Keep, Add, Scale, AtMost, Limit } kind = Gelu;
    int out = 0, in = 0, reach = 1, apart = 1;      // Conv: how many frames it looks at, and how far apart they are
    int a = 0, b = 0;                               // AtMost: value a is at most value b
    vector<float> w, bias;                          // Conv: [out][reach, the oldest first][in]
};

} // namespace

struct avc_speech_model {
    vector<Step> steps;
    vector<string> names;
    int width = 0;

    // A causal network ("causal" in its pack) instead of `steps`: each mel frame goes through it once, and a video frame's
    // values are what comes out at one of them, `ahead` mel frames past its own moment. It hears `window` mel frames
    // back; before the clip and after it, silence.
    vector<CausalStep> causal;
    int window = 16, ahead = 0;
    float silence = -7.5f;
    bool is_causal() const { return !causal.empty(); }
    int heard_by(int frame, double fps) const { return int(double(frame) * 80.0 / fps) + ahead; }     // the last mel frame of a video frame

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

// A causal network at work: one mel frame in, one row of values out. What comes out depends on the last `window` mel
// frames alone, so after `warm` it is the same numbers wherever in a clip it was started.
struct Causal {
    const avc_speech_model* model;
    vector<vector<float>> past;     // for each Conv that looks back: its last inputs, a ring of (reach - 1) * apart of them
    vector<size_t> at;              // where the oldest of them is
    vector<float> x, y, kept, seen;

    explicit Causal(const avc_speech_model* m) : model(m), past(m->causal.size()), at(m->causal.size(), 0) {
        for (size_t i = 0; i < m->causal.size(); ++i) {
            const CausalStep& s = m->causal[i];
            if (s.kind == CausalStep::Conv) past[i].assign(size_t(s.in) * size_t((s.reach - 1) * s.apart), 0.0f);
        }
    }

    // Has heard nothing but silence for as long as it can hear back.
    void hush() { const vector<float> none(80, model->silence); for (int i = 1; i < model->window; ++i) push(none.data()); }

    const vector<float>& push(const float* mel) {
        x.assign(mel, mel + 80);
        for (size_t i = 0; i < model->causal.size(); ++i) {
            const CausalStep& s = model->causal[i];
            switch (s.kind) {
            case CausalStep::Conv: {
                const size_t in = size_t(s.in), slots = size_t((s.reach - 1) * s.apart);
                const float* from = x.data();
                if (slots) {
                    vector<float>& ring = past[i];
                    seen.resize(in * size_t(s.reach));
                    for (int k = 0; k + 1 < s.reach; ++k) {
                        const float* slot = ring.data() + ((at[i] + size_t(k * s.apart)) % slots) * in;
                        std::copy(slot, slot + in, seen.data() + size_t(k) * in);
                    }
                    std::copy(x.begin(), x.end(), seen.begin() + long(size_t(s.reach - 1) * in));
                    std::copy(x.begin(), x.end(), ring.begin() + long(at[i] * in));
                    at[i] = (at[i] + 1) % slots;
                    from = seen.data();
                }
                const int n = s.in * s.reach;
                y.resize(size_t(s.out));
                for (int o = 0; o < s.out; ++o) y[size_t(o)] = s.bias[size_t(o)] + dot(s.w.data() + size_t(o) * size_t(n), from, n);
                std::swap(x, y);
                break;
            }
            case CausalStep::Gelu:
                for (float& v : x) v = 0.5f * v * (1.0f + std::erf(v * 0.70710678f));
                break;
            case CausalStep::Keep:
                kept = x;
                break;
            case CausalStep::Add:
                for (size_t k = 0; k < x.size(); ++k) x[k] += kept[k];
                break;
            case CausalStep::Scale:
                for (size_t k = 0; k < x.size(); ++k) x[k] *= s.w[k];
                break;
            case CausalStep::AtMost:
                x[size_t(s.a)] = std::min(x[size_t(s.a)], x[size_t(s.b)]);
                break;
            case CausalStep::Limit:
                for (float& v : x) v = std::min(std::max(v, 0.0f), 1.0f);
                break;
            }
        }
        return x;
    }
};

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

// "causal": how many mel frames the network hears back, how many past a video frame it is read, the mel value of silence.
void load_causal(const avc::Pack& pack, const vector<string>& program, avc_speech_model& model) {
    const avc::Array& about = pack.at("causal");
    if (about.count() != 3) throw std::runtime_error("speech model: 'causal' must have three values");
    model.window = int(about.f32()[0]);
    model.ahead = int(about.f32()[1]);
    model.silence = about.f32()[2];
    int channels = 80, kept = -1, back = 1;
    for (size_t i = 0; i < program.size(); ++i) {
        std::stringstream line(program[i]);
        const string id = "s" + std::to_string(i), bad = "speech model: step " + id + " does not fit";
        string kind;
        line >> kind;
        CausalStep s;
        auto weights = [&](const string& name) { const avc::Array& a = pack.at(name); return vector<float>(a.f32(), a.f32() + a.count()); };
        if (kind == "conv1d") {
            const avc::Array& w = pack.at(id + "_w");           // [out, reach, in]
            if (!(line >> s.apart) || s.apart < 1 || w.shape.size() != 3 || int(w.shape[2]) != channels || w.shape[1] < 1) throw std::runtime_error(bad);
            s.kind = CausalStep::Conv;
            s.out = int(w.shape[0]); s.reach = int(w.shape[1]); s.in = channels;
            s.w = weights(id + "_w");
            s.bias = weights(id + "_b");
            if (int(s.bias.size()) != s.out) throw std::runtime_error(bad);
            back += (s.reach - 1) * s.apart;
            channels = s.out;
        } else if (kind == "gelu") {
            s.kind = CausalStep::Gelu;
        } else if (kind == "keep") {
            s.kind = CausalStep::Keep;
            kept = channels;
        } else if (kind == "add") {
            s.kind = CausalStep::Add;
            if (kept != channels) throw std::runtime_error(bad);
        } else if (kind == "scale") {
            s.kind = CausalStep::Scale;
            s.w = weights(id + "_w");
            if (int(s.w.size()) != channels) throw std::runtime_error(bad);
        } else if (kind == "at_most") {
            s.kind = CausalStep::AtMost;
            if (!(line >> s.a >> s.b) || s.a < 0 || s.b < 0 || s.a >= channels || s.b >= channels) throw std::runtime_error(bad);
        } else if (kind == "limit") {
            s.kind = CausalStep::Limit;
        } else {
            throw std::runtime_error("speech model: unknown step '" + kind + "'");
        }
        model.causal.push_back(std::move(s));
    }
    if (model.causal.empty() || model.window < back || model.ahead < 0) throw std::runtime_error("speech model: 'causal' does not fit its steps");
    model.width = channels;
    if (int(model.names.size()) < channels) throw std::runtime_error("speech model: fewer names than outputs");
    model.names.resize(size_t(channels));
}

avc_speech_model* load_model(const string& path) {
    avc::Pack pack = avc::read_pack(path);
    auto model = std::make_unique<avc_speech_model>();
    model->names = lines_of(text_of(pack.at("names")));
    vector<string> program = lines_of(text_of(pack.at("program")));
    if (pack.count("causal")) {
        load_causal(pack, program, *model);
        return model.release();
    }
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

// The model's config file (config/speech_model.txt): settings go into `o`, "map" and "offset" lines are returned.
struct Config {
    std::map<string, vector<std::pair<string, double>>> maps;      // model output -> (avatar shape or "-", gain)
    vector<std::pair<string, double>> offsets;                      // avatar shape -> added to it after the map
    bool closures = true;                                           // shut the lips where the clip's M/B/P timings say
    double teeth[3] = {0, 0, 0};                                    // "teeth": bare at rest, left alone up to, at most (mm); most 0: no limit
    struct Bares { string shape; double mm; int turn; double lowers; };
    vector<Bares> bares;                                            // "bares": see TeethLimit
};

// How many times the network's jawOpen goes to the avatar; jaw_opening_mm 0: as it is.
double jaw_gain(const avc_speech_options& o) { return o.jaw_opening_mm > 0 ? o.jaw_opening_mm / (0.1 * o.jaw_mm_per_unit) : 1.0; }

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
        } else if (key == "offset") {
            string to;
            if (!(in >> to >> value)) throw bad();
            config.offsets.emplace_back(to, value);
        } else if (key == "teeth") {
            double* t = config.teeth;
            if (!(in >> t[0] >> t[1] >> t[2]) || !(t[2] > t[1])) throw bad();
        } else if (key == "bares") {
            Config::Bares b{"", 0, 0, 0};
            if (!(in >> b.shape >> b.mm)) throw bad();
            in >> b.turn >> b.lowers;
            if (b.turn < 0 || b.turn > 2 || (b.turn > 0 && !(b.mm > 0))) throw bad();
            config.bares.push_back(b);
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
        } else if (key == "closures") {
            config.closures = value != 0;
        } else {
            throw bad();
        }
    }
    return config;
}

// Which model output drives which avatar shape, and how strongly: by name, or as the config says.
struct Route {
    int output, shape;
    double weight;
};

// The config's offsets, by the avatar's shape numbers.
vector<std::pair<int, double>> offsets_of(const Config& config, const std::map<string, int>& shape) {
    vector<std::pair<int, double>> out;
    for (const auto& [name, value] : config.offsets) {
        auto it = shape.find(name);
        if (it == shape.end()) throw std::runtime_error("speech config: the avatar has no shape '" + name + "'");
        out.emplace_back(it->second, value);
    }
    return out;
}

vector<Route> routes_of(const vector<string>& outputs, const Config& config, const std::map<string, int>& shape) {
    vector<Route> routes;
    for (int c = 0; c < int(outputs.size()); ++c) {
        const string& name = outputs[size_t(c)];
        vector<std::pair<string, double>> targets = {{name, 1.0}};
        auto listed = config.maps.find(name);
        if (listed != config.maps.end()) targets = listed->second;
        for (const auto& [target, weight] : targets) {
            if (target == "-") continue;
            auto it = shape.find(target);
            if (it == shape.end()) {
                if (listed != config.maps.end()) throw std::runtime_error("speech config: the avatar has no shape '" + target + "'");
                continue;       // an output the avatar has no shape for
            }
            routes.push_back({c, it->second, weight});
        }
    }
    for (const auto& [name, targets] : config.maps)
        if (std::find(outputs.begin(), outputs.end(), name) == outputs.end())
            throw std::runtime_error("speech config: the model has no output '" + name + "'");
    return routes;
}

// How much of the upper teeth speech shows. A network taught on other faces raises this rig's upper lip further than a
// person's: with tcb3 the avatar showed 6.6 mm of its upper incisors on the average and up to 12.8, the whole crown, over a
// lower lip that hides the lower ones, like a rabbit (the user, 23 Dec 2026); a speaker shows some 2 to 5. So the config says
// how many millimetres each shape bares, and what is over the limit is taken off the shapes that raise the lip: first off
// those that only do that (turn 1), then off the rounding (turn 2), which also lowers the lower lip: that opening the jaw
// gives instead. Up to teeth[1] nothing changes; from there it nears teeth[2] without a corner. Frame by frame: no delay.
struct TeethLimit {
    struct Bare { int shape; double mm; int turn; double lowers; };
    double rest = 0, from = 0, most = 0, jaw_mm = 1;
    int jaw = -1;
    vector<Bare> bares;

    TeethLimit() = default;
    TeethLimit(const Config& config, const std::map<string, int>& shape, const avc_speech_options& o)
        : rest(config.teeth[0]), from(config.teeth[1]), most(config.teeth[2]), jaw_mm(o.jaw_mm_per_unit) {
        for (const Config::Bares& b : config.bares) {
            auto it = shape.find(b.shape);
            if (it == shape.end()) throw std::runtime_error("speech config: the avatar has no shape '" + b.shape + "'");
            bares.push_back({it->second, b.mm, b.turn, b.lowers});
        }
        if (auto it = shape.find("jawOpen"); it != shape.end()) jaw = it->second;
    }

    void apply(double* w) const {
        if (!(most > 0)) return;
        double shown = rest;
        for (const Bare& b : bares) shown += b.mm * w[b.shape];
        if (shown <= from) return;
        double over = shown - (from + (most - from) * (1 - std::exp(-(shown - from) / (most - from))));
        double lowered = 0;
        for (int turn = 1; turn <= 2 && over > 0; ++turn) {
            double have = 0;
            for (const Bare& b : bares) if (b.turn == turn) have += b.mm * w[b.shape];
            if (!(have > 0)) continue;
            const double off = std::min(over / have, 1.0);
            for (const Bare& b : bares)
                if (b.turn == turn) {
                    lowered += b.lowers * w[b.shape] * off;
                    w[b.shape] *= 1 - off;
                }
            over -= off * have;
        }
        if (jaw >= 0 && jaw_mm > 0) w[jaw] = std::min(w[jaw] + lowered / jaw_mm, std::max(w[jaw], 1.0));
    }
};

const char* const OPENERS[] = {"mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper"};

// Steps 4 and 5 of avc_speech_from_samples, for a whole clip: `raw` [frames][outputs.size()] from the network to
// the avatar's shapes [frames][avatar_count] by the config, then the jaw's gain, the limit, smoothing and the M/B/P
// closures. Also what avc_speech_shape gives for scores that came from another writing of the network (Core ML).
vector<double> shape_clip(const float* raw, int frames, const vector<string>& outputs, const Config& config, const avc_speech_options& o,
                          const double* closure_t0, const double* closure_t1, int closure_count,
                          const char* const* avatar_names, int avatar_count, int& used_closures, double& gain) {
    const int width = int(outputs.size());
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
    for (const Route& r : routes_of(outputs, config, shape))
        for (int f = 0; f < frames; ++f) at(f, r.shape) += r.weight * double(raw[size_t(f) * size_t(width) + size_t(r.output)]);
    for (const auto& [a, value] : offsets_of(config, shape))
        for (int f = 0; f < frames; ++f) at(f, a) += value;

    // 5. Shaping, in the order SpeechDriver.swift did it; from here on only the avatar's names matter.
    int jaw = find("jawOpen");
    gain = jaw_gain(o);
    if (jaw >= 0)
        for (int f = 0; f < frames; ++f) at(f, jaw) *= gain;
    if (o.clamp)
        for (double& v : s) v = std::min(std::max(v, 0.0), 1.0);
    const TeethLimit teeth(config, shape, o);
    if (avatar_count > 0)
        for (int f = 0; f < frames; ++f) teeth.apply(&at(f, 0));
    if (o.smooth_ms > 0) {
        double keep = std::exp(-(1000.0 / o.fps) / o.smooth_ms);
        for (int f = 1; f < frames; ++f)
            for (int a = 0; a < avatar_count; ++a) at(f, a) = keep * at(f - 1, a) + (1 - keep) * at(f, a);
    }
    used_closures = 0;
    if (config.closures && closure_count > 0 && closure_t0 && closure_t1 && jaw >= 0) {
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
        int close = find("mouthClose"), press[2] = {find("mouthPressLeft"), find("mouthPressRight")};
        for (int f = 0; f < frames; ++f) {
            double e = env[size_t(f)];
            if (!(e > 0)) continue;
            for (const char* name : OPENERS) {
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
    return s;
}


} // namespace

avc_speech_model* avc_speech_model_load(const char* pack_path, char* error, size_t error_size) {
    try {
        return load_model(pack_path);
    } catch (...) {
        const avc::Caught e;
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
        const int width = model->width, window = model->window;

        // 1. Mel spectrogram at 16 kHz.
        auto clock = std::chrono::steady_clock::now();
        vector<double> audio = to_16k(samples, sample_count, sample_rate);
        MelConfig mel_config;
        int mel_frames = 0;
        vector<double> mel = mel_spectrogram(audio, mel_config, mel_frames);
        const int whole = model->is_causal() ? int(double(audio.size()) / 16000.0 * o.fps) : 0;
        if (model->is_causal() ? whole < 1 : mel_frames < window) throw std::runtime_error("speech: the clip is too short (under 0.2 s)");
        // 2. One window of 16 mel frames per video frame; the last one ends where the clip ends. (A causal network: the
        // mel frame each video frame is read at.)
        vector<int> starts;
        for (int i = 0; i < whole; ++i) starts.push_back(model->heard_by(i, o.fps));
        for (int i = 0; !model->is_causal(); ++i) {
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
        // A causal network: each thread a stretch of the clip, begun as far back as the network hears.
        auto work_causal = [&](int part) {
            const int first = int(long(frames) * part / workers), end = int(long(frames) * (part + 1) / workers);
            Causal net(model);
            float one[80];
            int f = first;
            for (int c = starts[size_t(first)] - window + 1; f < end; ++c) {
                for (int m = 0; m < 80; ++m) one[m] = c >= 0 && c < mel_frames ? float(mel[size_t(m) * size_t(mel_frames) + size_t(c)]) : model->silence;
                const vector<float>& got = net.push(one);
                for (; f < end && starts[size_t(f)] == c; ++f) std::copy(got.begin(), got.end(), raw.begin() + long(f) * width);
            }
        };
        auto run = [&](int part) { if (model->is_causal()) work_causal(part); else work(part); };
        vector<std::thread> pool;
        for (int k = 1; k < workers; ++k) pool.emplace_back(run, k);
        run(0);
        for (std::thread& t : pool) t.join();
        double seconds_model = since(clock);

        // 4. and 5. From the model's outputs to the avatar's shapes, and their shaping (shape_clip).
        vector<string> outputs(model->names.begin(), model->names.begin() + width);
        // (A stream of a causal network has given its last frame before it knows that it is the last: a closure in what is
        // left of the clip after it cannot shut the lips in it. So here too.)
        if (model->is_causal())
            while (closure_count > 0 && closure_t0 && closure_t1 && (closure_t0[closure_count - 1] + closure_t1[closure_count - 1]) / 2 * o.fps >= frames) --closure_count;
        int used_closures = 0;
        double gain = 1;
        vector<double> s = shape_clip(raw.data(), frames, outputs, config, o, closure_t0, closure_t1, closure_count,
                                      avatar_names, avatar_count, used_closures, gain);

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
    } catch (...) {
        const avc::Caught e;
        return fail(error, error_size, e.what());
    }
}

int avc_speech_shape(const float* scores, int frame_count, const char* const* output_names, int output_count,
                     const double* closure_t0, const double* closure_t1, int closure_count,
                     const char* const* avatar_names, int avatar_count, const avc_speech_options* options,
                     float* out, char* error, size_t error_size) {
    try {
        if (!scores || !output_names || !out || frame_count < 0 || output_count <= 0) throw std::runtime_error("speech: missing scores, names or result");
        avc_speech_options o;
        if (options) o = *options; else avc_speech_default_options(&o);
        Config config;
        if (o.config_path && o.config_path[0]) config = read_config(o.config_path, o);
        if (!(o.fps > 0)) throw std::runtime_error("speech: the frame rate must be positive");
        vector<string> outputs;
        for (int c = 0; c < output_count; ++c) outputs.emplace_back(output_names[c] ? output_names[c] : "");
        int used_closures = 0;
        double gain = 1;
        vector<double> s = shape_clip(scores, frame_count, outputs, config, o, closure_t0, closure_t1, closure_count,
                                      avatar_names, avatar_count, used_closures, gain);
        for (size_t i = 0; i < size_t(frame_count) * size_t(avatar_count); ++i) out[i] = float(s[i]);
        return 0;
    } catch (...) {
        const avc::Caught e;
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
    } catch (...) {
        const avc::Caught e;
        return fail(error, error_size, e.what());
    }
}

// ------------------------------------------------------------------------------------ stream

// The same steps as avc_speech_from_samples, each done as soon as the sound it needs has arrived.
struct avc_speech_stream {
    const avc_speech_model* model = nullptr;
    avc_speech_options o{};
    double rate = 16000, ratio = 1, cutoff = 1, half = 16;
    bool resample = false;
    int avatar_count = 0, jaw = -1, close = -1, press[2] = {-1, -1};
    vector<int> openers;
    vector<Route> routes;
    vector<std::pair<int, double>> offsets;
    TeethLimit teeth;
    double gain = 1, keep = 0;
    MelConfig mel_config;
    std::unique_ptr<MelMaker> maker;

    vector<float> in;           // the sound at its own rate, from sample in_base on (only when it must be resampled)
    size_t in_base = 0, in_total = 0, made_16k = 0;
    vector<double> emph;        // 16 kHz, pre-emphasised, from sample emph_base on
    size_t emph_base = 0, audio_total = 0;
    double previous = 0;        // the 16 kHz sample before the next one
    vector<double> mel;         // [frame][band], from frame mel_base on
    int mel_base = 0, mel_made = 0;
    vector<float> frames;       // every frame made so far, [frame][avatar shape]
    int frames_made = 0;
    vector<double> smooth;      // the frame before, after gain, limit and smoothing (before closures)
    vector<double> t0, t1;
    bool finished = false, use_closures = true;
    std::unique_ptr<Causal> net;    // a causal network, and how many mel frames it has heard
    int fed = 0;
    Tensor a, b;
    vector<float> cols, input, raw;
    vector<double> row, shut, piece;

    void add_16k(double x) {
        emph.push_back(x - (audio_total ? mel_config.preemphasis * previous : 0.0));
        previous = x;
        ++audio_total;
    }

    // To 16 kHz: the same sum as to_16k, for every output sample whose input has all arrived
    // (at the end: for the rest, cut off at the clip's end as there).
    void convert(bool end) {
        size_t limit = end ? size_t(std::floor(double(in_total) * ratio)) : SIZE_MAX;
        for (; made_16k < limit; ++made_16k) {
            double at = double(made_16k) / ratio, sum = 0;
            long first = long(std::ceil(at - half)), last = long(std::floor(at + half));
            if (!end && last > long(in_total) - 1) break;
            for (long j = std::max(0L, first); j <= std::min(long(in_total) - 1, last); ++j) {
                double t = double(j) - at, s = cutoff * t;
                double sinc = std::abs(s) < 1e-12 ? 1.0 : std::sin(PI * s) / (PI * s);
                sum += in[size_t(j) - in_base] * cutoff * sinc * (0.5 + 0.5 * std::cos(PI * t / half));
            }
            add_16k(sum);
        }
        long needed = std::max(0L, long(std::ceil(double(made_16k) / ratio - half)));       // the next sample's first input
        if (size_t(needed) > in_base + 4096) {
            in.erase(in.begin(), in.begin() + long(size_t(needed) - in_base));
            in_base = size_t(needed);
        }
    }

    void make_mel(bool end) {
        const size_t n = size_t(mel_config.n_fft), hop = size_t(mel_config.hop);
        size_t total = end ? 1 + audio_total / hop : SIZE_MAX;
        piece.resize(n);
        while (size_t(mel_made) < total) {
            size_t centre = size_t(mel_made) * hop;
            if (!end && centre + n / 2 > audio_total) break;
            for (size_t k = 0; k < n; ++k) {
                long index = long(centre + k) - long(n / 2);
                piece[k] = index >= 0 && size_t(index) < audio_total ? emph[size_t(index) - emph_base] : 0.0;
            }
            mel.resize(mel.size() + size_t(mel_config.mels));
            maker->frame(piece.data(), mel.data() + mel.size() - size_t(mel_config.mels));
            ++mel_made;
        }
        long needed = std::max(0L, long(size_t(mel_made) * hop) - long(n / 2));
        if (size_t(needed) > emph_base + 4096) {
            emph.erase(emph.begin(), emph.begin() + long(size_t(needed) - emph_base));
            emph_base = size_t(needed);
        }
    }

    int start_of(int frame) const { return int(double(frame) * (80.0 / o.fps)); }

    // A causal network: every mel frame goes through it as soon as it is there; at the end, silence for the frames left.
    void make_causal(bool end) {
        const int total = end ? int(double(audio_total) / 16000.0 * o.fps) : INT_MAX;
        if (end && total < 1) throw std::runtime_error("speech: the clip is too short (under 0.2 s)");
        while (frames_made < total && (end || fed < mel_made)) {
            for (int m = 0; m < 80; ++m) input[size_t(m)] = fed < mel_made ? float(mel[size_t(fed - mel_base) * 80 + size_t(m)]) : model->silence;
            const vector<float>& got = net->push(input.data());
            while (frames_made < total && model->heard_by(frames_made, o.fps) == fed) {
                std::copy(got.begin(), got.end(), raw.begin());
                shape(false);
            }
            ++fed;
        }
        const int needed = std::min(fed, mel_made);
        if (needed > mel_base + 256) {
            mel.erase(mel.begin(), mel.begin() + long(needed - mel_base) * mel_config.mels);
            mel_base = needed;
        }
    }

    void make_frames(bool end) {
        if (net) return make_causal(end);
        const int window = 16;
        while (start_of(frames_made) + window <= mel_made) emit(start_of(frames_made), false);
        if (end) {
            if (mel_made < window) throw std::runtime_error("speech: the clip is too short (under 0.2 s)");
            emit(std::max(0, mel_made - window), true);         // the last window ends where the clip ends
        }
        // What the next frame can still need: its own window, or the last 16 mel frames if the clip ends here.
        int needed = std::max(0, std::min(start_of(frames_made), mel_made - window));
        if (needed > mel_base + 256) {
            mel.erase(mel.begin(), mel.begin() + long(needed - mel_base) * mel_config.mels);
            mel_base = needed;
        }
    }

    void emit(int start, bool last) {
        const int window = 16;
        for (int m = 0; m < 80; ++m)
            for (int t = 0; t < window; ++t) input[size_t(m * window + t)] = float(mel[size_t(start + t - mel_base) * 80 + size_t(m)]);
        model->run(input.data(), raw.data(), a, b, cols);
        shape(last);
    }

    // The network's values in `raw` to the next frame of the avatar's shapes.
    void shape(bool last) {
        const int f = frames_made;
        std::fill(row.begin(), row.end(), 0.0);
        for (const Route& r : routes) row[size_t(r.shape)] += r.weight * double(raw[size_t(r.output)]);
        for (const auto& [i, value] : offsets) row[size_t(i)] += value;
        if (jaw >= 0) row[size_t(jaw)] *= gain;
        if (o.clamp)
            for (double& v : row) v = std::min(std::max(v, 0.0), 1.0);
        teeth.apply(row.data());
        if (o.smooth_ms > 0 && f > 0)
            for (int i = 0; i < avatar_count; ++i) row[size_t(i)] = keep * smooth[size_t(i)] + (1 - keep) * row[size_t(i)];
        smooth = row;
        // M/B/P: how far the lips must be shut in this frame, from the closures known by now.
        double e = 0;
        if (jaw >= 0 && use_closures) {
            const double attack = 0.07, release = 0.05, t = (f + 0.5) / o.fps;
            for (size_t k = 0; k < t0.size(); ++k) {
                double up = std::min(std::max((t - (t0[k] - attack)) / attack, 0.0), 1.0);
                double down = std::min(std::max(((t1[k] + release) - t) / release, 0.0), 1.0);
                double x = std::min(up, down);
                e = std::max(e, x * x * (3 - 2 * x));
                int mid = std::max(int((t0[k] + t1[k]) / 2 * o.fps), 0);
                if (mid == f || (last && mid > f)) e = 1;       // at least one frame fully shut
            }
        }
        shut = row;
        if (e > 0) {
            for (int i : openers) shut[size_t(i)] *= 1 - e;
            double lifted = shut[size_t(jaw)] * (1 - 0.5 * e);
            shut[size_t(jaw)] = lifted;
            if (close >= 0) shut[size_t(close)] = std::max(shut[size_t(close)], e * o.seal_ratio * lifted);
            for (int i : press)
                if (i >= 0) shut[size_t(i)] = std::max(shut[size_t(i)], 0.2 * e);
        }
        for (double v : shut) frames.push_back(float(v));
        ++frames_made;
    }

    void advance(bool end) {
        if (resample) convert(end);
        make_mel(end);
        make_frames(end);
    }
};

avc_speech_stream* avc_speech_stream_create(const avc_speech_model* model, double sample_rate, const char* const* avatar_names, int avatar_count,
                                            const avc_speech_options* options, char* error, size_t error_size) {
    try {
        if (!model) throw std::runtime_error("speech: missing model");
        auto s = std::make_unique<avc_speech_stream>();
        s->model = model;
        if (options) s->o = *options; else avc_speech_default_options(&s->o);
        Config config;
        if (s->o.config_path && s->o.config_path[0]) config = read_config(s->o.config_path, s->o);
        s->o.config_path = nullptr;
        if (!(s->o.fps > 0) || !(sample_rate > 0)) throw std::runtime_error("speech: frame rate and sample rate must be positive");
        s->rate = sample_rate;
        s->resample = std::abs(sample_rate - 16000) >= 1e-6;
        s->ratio = 16000 / sample_rate;
        s->cutoff = std::min(1.0, s->ratio);
        s->half = 16 / s->cutoff;
        s->avatar_count = avatar_count;
        std::map<string, int> shape;
        for (int a = 0; a < avatar_count; ++a)
            if (avatar_names && avatar_names[a]) shape.emplace(avatar_names[a], a);
        auto find = [&](const char* name) {
            auto it = shape.find(name);
            return it == shape.end() ? -1 : it->second;
        };
        s->routes = routes_of(model->names, config, shape);
        s->offsets = offsets_of(config, shape);
        s->teeth = TeethLimit(config, shape, s->o);
        s->jaw = find("jawOpen");
        s->close = find("mouthClose");
        s->press[0] = find("mouthPressLeft");
        s->press[1] = find("mouthPressRight");
        for (const char* name : OPENERS)
            if (int i = find(name); i >= 0) s->openers.push_back(i);
        s->gain = jaw_gain(s->o);
        s->use_closures = config.closures;
        s->keep = s->o.smooth_ms > 0 ? std::exp(-(1000.0 / s->o.fps) / s->o.smooth_ms) : 0;
        s->maker = std::make_unique<MelMaker>(s->mel_config);
        s->input.resize(80 * 16);
        s->raw.resize(size_t(model->width));
        s->row.resize(size_t(avatar_count));
        s->smooth.resize(size_t(avatar_count));
        if (model->is_causal()) {
            s->net = std::make_unique<Causal>(model);
            s->net->hush();
        }
        return s.release();
    } catch (...) {
        const avc::Caught e;
        fail(error, error_size, e.what());
        return nullptr;
    }
}

void avc_speech_stream_free(avc_speech_stream* stream) { delete stream; }

void avc_speech_stream_add_closure(avc_speech_stream* stream, double t0, double t1) {
    if (!stream) return;
    stream->t0.push_back(t0);
    stream->t1.push_back(t1);
}

int avc_speech_stream_add_closures_json(avc_speech_stream* stream, const char* closures_json_path, char* error, size_t error_size) {
    if (!stream || !closures_json_path) return -1;
    try {
        size_t before = stream->t0.size();
        read_closures(closures_json_path, stream->t0, stream->t1);
        return int(stream->t0.size() - before);
    } catch (...) {
        const avc::Caught e;
        fail(error, error_size, e.what());
        return -1;
    }
}

int avc_speech_stream_push(avc_speech_stream* stream, const float* samples, size_t sample_count) {
    if (!stream || stream->finished || (sample_count > 0 && !samples)) return -1;
    try {
        if (stream->resample) {
            stream->in.insert(stream->in.end(), samples, samples + sample_count);
            stream->in_total += sample_count;
        } else {
            for (size_t i = 0; i < sample_count; ++i) stream->add_16k(double(samples[i]));
        }
        stream->advance(false);
        return stream->frames_made;
    } catch (...) {
        return -1;
    }
}

int avc_speech_stream_finish(avc_speech_stream* stream, char* error, size_t error_size) {
    if (!stream) return -1;
    if (stream->finished) return stream->frames_made;
    try {
        stream->advance(true);
        stream->finished = true;
        return stream->frames_made;
    } catch (...) {
        const avc::Caught e;
        stream->finished = true;
        fail(error, error_size, e.what());
        return -1;
    }
}

int avc_speech_stream_frame_count(const avc_speech_stream* stream) { return stream ? stream->frames_made : 0; }

int avc_speech_stream_read(const avc_speech_stream* stream, int first, int count, float* out) {
    if (!stream || !out || first < 0 || count <= 0) return 0;
    int n = std::min(count, stream->frames_made - first);
    if (n <= 0) return 0;
    size_t width = size_t(stream->avatar_count);
    std::copy(stream->frames.begin() + long(size_t(first) * width), stream->frames.begin() + long(size_t(first + n) * width), out);
    return n;
}

double avc_speech_stream_fps(const avc_speech_stream* stream) { return stream ? stream->o.fps : 0; }

double avc_speech_stream_lookahead(const avc_speech_stream* stream) {
    if (!stream) return 0;
    const MelConfig& c = stream->mel_config;
    // A frame's window is 16 mel frames from (at most one mel frame before) its own moment; the last of
    // them reaches half an FFT window further; resampling needs a few samples more.
    // (A causal network's last mel frame is `ahead` of them past the frame's moment.)
    double seconds = ((stream->net ? stream->model->ahead : 16.0) * c.hop + c.n_fft / 2.0) / c.sample_rate;
    return seconds + (stream->resample ? (stream->half + 1) / stream->rate : 0.0);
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
    } catch (...) {
        const avc::Caught e;
        return fail(error, error_size, e.what());
    }
}

void avc_wav_free(float* samples) { delete[] samples; }
