// From a speech clip to blendshape weights, one row per video frame, without Core ML or any
// other library: the phone-independent twin of the iOS app's Sources/Audio (the main app's mel
// code and lip-sync model) and Sources/SpeechDriver.swift.
//
//   samples -> 16 kHz -> mel spectrogram (80 bands, 12.5 ms hop) -> a window of 16 mel frames per
//   video frame -> the lip-sync network -> the avatar's own blendshapes (by the model's config)
//   -> jaw gain from the rig, limit, smoothing, M/B/P closures
//
// The network comes as a pack written by tools/export_speech_model.py from the Core ML file.
// What else is particular to a model (frame rate, gain, smoothing, which output drives which
// avatar shape) comes from a text file, config/speech_model.txt, so another model that takes
// the same mel windows needs a new pack and a new config, not new code.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct avc_speech_model avc_speech_model;

avc_speech_model* avc_speech_model_load(const char* pack_path, char* error, size_t error_size);
void avc_speech_model_free(avc_speech_model* model);
int avc_speech_model_width(const avc_speech_model* model);                  // values per frame
const char* avc_speech_model_name(const avc_speech_model* model, int i);    // name of value i

typedef struct {
    double fps;                 // video frames per second (30)
    double jaw_opening_mm;      // how far a model output of 0.1 should open the lips (10)
    double jaw_mm_per_unit;     // from the rig: mm the lips open per unit of jawOpen (32.758)
    double seal_ratio;          // from the rig: how much mouthClose cancels one unit of jawOpen (0.8412)
    int clamp;                  // limit weights to 0..1 (1)
    double smooth_ms;           // one-pole low-pass time constant, 0 = off (36)
    int threads;                // 0 = as many as the processor has, at most 4
    const char* config_path;    // the model's config file (see config/speech_model.txt); its settings replace the
                                // ones above. NULL or "": the values above, each output to the shape of the same name
} avc_speech_options;

void avc_speech_default_options(avc_speech_options* options);

typedef struct {
    int frame_count, model_width, avatar_width;
    float* model_scores;        // [frame_count * model_width]   straight from the network
    float* avatar_frames;       // [frame_count * avatar_width]  the avatar's shapes after mapping, gain, limit,
                                //                               smoothing and closures; shapes nothing drives stay 0
    float* mel;                 // [80 * mel_frames], band by band
    int mel_frames;
    double jaw_gain;
    int closure_count;
    int sample_count;           // samples at 16 kHz
    double seconds_mel, seconds_model;
} avc_speech_take;

// samples: one channel, -1..1, at sample_rate (resampled here when it is not 16 kHz).
// closure_t0/t1: seconds during which the lips must be shut (M/B/P); may be NULL with closure_count 0.
// avatar_names: the avatar's blendshape names in drawing order.
// Returns 0 on success; free the take with avc_speech_take_free.
int avc_speech_from_samples(const avc_speech_model* model, const float* samples, size_t sample_count, double sample_rate,
                            const double* closure_t0, const double* closure_t1, int closure_count,
                            const char* const* avatar_names, int avatar_count, const avc_speech_options* options,
                            avc_speech_take* out, char* error, size_t error_size);

// The same from files: a WAV (PCM 8/16/24/32 bit or 32 bit float; several channels are averaged),
// optionally the clip's closures JSON ({"closures": [{"t0": .., "t1": ..}, ..]}; NULL or "" for none)
// and a text file with the avatar's blendshape names, one per line (render data's blendshapes.txt).
int avc_speech_from_wav(const avc_speech_model* model, const char* wav_path, const char* closures_json_path,
                        const char* avatar_names_path, const avc_speech_options* options,
                        avc_speech_take* out, char* error, size_t error_size);

void avc_speech_take_free(avc_speech_take* take);

// A WAV's samples as one channel of floats (-1..1) at the file's own rate, for playing it.
// Returns 0 on success; free with avc_wav_free.
int avc_wav_read(const char* wav_path, float** samples, size_t* sample_count, double* sample_rate, char* error, size_t error_size);
void avc_wav_free(float* samples);

#ifdef __cplusplus
}
#endif
