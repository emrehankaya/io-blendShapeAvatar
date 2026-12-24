// The video an avatar is made from: what to tell the person while it is filmed, and which of its frames to use
// (README, "Videoyla çekim"). Both phone apps film and choose with this code, so they behave alike, and the Mac can
// hold it to videos that were filmed before (core/tools/film_cli.cpp) without anyone standing before a camera.
//
// The person is led through six parts: straight ahead, the head turned slowly to one side, then to the other, the phone
// lowered so that it sees under the chin, the head bent down so that it sees the top of the hair, and the teeth bared.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Where the face is in a picture and which way it looks.
typedef struct {
    float yaw;                  // degrees; positive when the face points towards the picture's right
    float pitch;                // degrees; positive when the camera sees it from below (the chin up, or the phone low)
    float roll;                 // degrees; positive when the picture's right eye is the lower one
    float height;               // forehead to chin and all between, a share of the picture's height
    float center_x, center_y;   // the middle of the landmarks' box, 0...1 from the left and the top
    float lips;                 // the gap between the lips over the distance between the pupils
} avc_face_reading;

// points: MediaPipe's 478 landmarks as it gives them, x y z each, fractions of the picture (z on the scale of x).
// pose: its 4 x 4 facial transformation matrix, a column after another, or NULL (the eye corners' depth then has to do).
// Returns 1, or 0 when the points do not show a face.
int avc_read_face(const float* points, const float* pose, int width, int height, avc_face_reading* reading);

// ---- filming

enum { AVC_FILM_FRONT, AVC_FILM_SIDE, AVC_FILM_OTHER_SIDE, AVC_FILM_BELOW, AVC_FILM_TOP, AVC_FILM_TEETH, AVC_FILM_DONE };
#define AVC_FILM_PARTS 6

// The head's turns that are to be filmed, from AVC_FILM_REACH degrees on one side to as many on the other, in equal
// steps; the middle one is straight ahead. The apps draw one line of their ring for each.
#define AVC_FILM_TURNS 37
#define AVC_FILM_REACH 48.0f

enum {
    AVC_ADVICE_KEEP, AVC_ADVICE_NO_FACE, AVC_ADVICE_CLOSER, AVC_ADVICE_FARTHER, AVC_ADVICE_CENTRE, AVC_ADVICE_UPRIGHT,
    AVC_ADVICE_STRAIGHT, AVC_ADVICE_STILL, AVC_ADVICE_MOUTH_SHUT, AVC_ADVICE_TURN, AVC_ADVICE_TURN_ON, AVC_ADVICE_OTHER_WAY,
    AVC_ADVICE_SLOWER, AVC_ADVICE_FACE_CAMERA, AVC_ADVICE_LOWER, AVC_ADVICE_LOWER_LESS, AVC_ADVICE_RAISE, AVC_ADVICE_TEETH, AVC_ADVICE_BEND, AVC_ADVICE_BENT
};

typedef struct {
    int part;                       // the part being filmed (before filming: AVC_FILM_FRONT), AVC_FILM_DONE after the last
    int advice;
    int ready;                      // before filming: the face is where it should be, filming can begin
    float progress;                 // of the part, 0...1
    float turn;                     // the head's turn from where it was straight ahead, degrees; 0 without a face
    int side;                       // -1 or 1: the side turned to first (the sign of its turn); 0 until it is known
    int may_skip;                   // the part has taken so long that the person may be offered to leave it out
    double seconds;                 // since filming began
} avc_film_state;

typedef struct avc_filming avc_filming;
avc_filming* avc_filming_create(void);
void avc_filming_free(avc_filming* filming);
// As it was when it was made.
void avc_filming_reset(avc_filming* filming);
// Filming begins now. Times are seconds on any clock that only goes forward.
void avc_filming_start(avc_filming* filming, double now);
// A picture was looked at: its reading, or NULL when it shows no face. Some eight or more a second.
void avc_filming_reading(avc_filming* filming, double now, const avc_face_reading* reading);
// Leaves the present part out.
void avc_filming_skip(avc_filming* filming, double now);
void avc_filming_state(const avc_filming* filming, avc_film_state* state);
// turned: AVC_FILM_TURNS values, 1 where that turn has been filmed (slowly enough to be sharp).
void avc_filming_turns(const avc_filming* filming, unsigned char* turned);
// When a part was filmed, seconds from the start of filming. Returns 0 when it has not been (or was left out).
int avc_filming_part(const avc_filming* filming, int part, double* from, double* to);

// What the apps show, in Turkish: a part's title, and an advice.
const char* avc_film_title(int part);
const char* avc_film_words(int advice);

// ---- choosing frames

typedef struct {
    double seconds;
    int found;                      // 1 when a face was found
    avc_face_reading face;
    float sharpness, eyes_open, mouth_open;     // avc_measure_photo's
} avc_film_frame;

// The frames that show the head turned by about `turn` degrees (0: from the front), upright, sharp, eyes open and mouth
// shut: at most `most` of them, the best first, at least a quarter of a second apart. Returns how many there are.
// near: a moment of the video they should not be far from (where the front was taken: the light changes on the way round),
// or a negative number. Only frames in which the face is steady (below) are taken, unless there is none.
int avc_film_choose_view(const avc_film_frame* frames, int count, float turn, double near, int most, int* chosen);

// Whether the face is there and moves evenly in the frames about frame i as well, a third of a second to each side. Where it
// comes and goes the landmarks are guesses: in one video a bent head's curls were taken for a face looking at the camera.
int avc_film_steady(const avc_film_frame* frames, int count, int i);

// Frames that together see the head from as many sides as possible, for finding the cameras: at most `most`, in the
// order of the video. Returns how many. (The apps hand it the sharpest frame of every direction.)
int avc_film_choose_spread(const avc_film_frame* frames, int count, int most, int* chosen);

// The frames an avatar is made from (avatar_core_make.h): the best of the front and of 35 degrees to each side, and round
// them the sharpest frames of ever other directions, far round to the ears and under the chin too. The mouth is shut in
// them and the face steady. At most `most`, in the order of the video. Returns how many.
int avc_film_choose_round(const avc_film_frame* frames, int count, int most, int* chosen);

// The frames without a usable face that the hair is made with. The top of the head: the stretches of the video in which the head is
// bent down to the camera, by ten degrees more than the person holds it when looking ahead (tools/head_bends.py does the same for the
// Mac). And its sides and back: the stretches in which no face is found because the head is turned away. Both evenly gone through, at least
// 0.35 and 0.5 s apart and 0.15 s from the frames already `taken`. At most `most`, in the order of the video. Returns how many.
int avc_film_choose_top(const avc_film_frame* frames, int count, const int* taken, int taken_count, int most, int* chosen);

// Frames between those of the head turned away (`taken`: all that were chosen so far), for following the camera round it
// (avc_maker_add_link): from one to the next the head turns too far for its hair to be known again. At least 0.2 s apart, at
// most `most`, in the order of the video. Returns how many; 0 when the face is never lost to the side.
int avc_film_choose_links(const avc_film_frame* frames, int count, const int* taken, int taken_count, int most, int* chosen);

// Frames that see the face from straight on with the eyes open (avc_maker_add_look reads the lids from them). At most `most`, evenly through
// the video. Returns how many.
int avc_film_choose_ahead(const avc_film_frame* frames, int count, int most, int* chosen);

// The frames in which the person bares their teeth towards the camera (avc_maker_add_teeth measures them): the lips well apart. Whether the
// teeth are together is seen in the frames themselves. At most `most`, evenly through the video. Returns how many.
int avc_film_choose_teeth(const avc_film_frame* frames, int count, int most, int* chosen);

// How sharp a picture is whatever it shows, for choosing between neighbours of a video. `channels` bytes a pixel, `row_bytes` a row.
float avc_film_sharpness(const unsigned char* pixels, int width, int height, int channels, int row_bytes);

#ifdef __cplusplus
}
#endif
