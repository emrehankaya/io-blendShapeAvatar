#include "avatar_core_quality.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "avatar_core.h"

// The same steps, in the same order, as tests/reference.py photo_quality(): the check holds this file to it.
namespace {

const int SKIN_LANDMARKS = 468;     // the rest are the irises, which move inside the eye
const int CELLS = 512;              // the width the face is brought to before its detail is measured

// MediaPipe's landmark numbers: the middle of each eye's upper and lower lid, the middle of the lips' inner edges,
// and the top of the forehead and the chin on the face's midline.
const int LIDS[2][2] = {{159, 145}, {386, 374}};
const int LIPS[2] = {13, 14};
const int MIDLINE[2] = {10, 152};
// An eye's width and the mouth's width as shares of the midline's length, in photos taken from the front (the
// medians of 25 saved front photos; 0.155 to 0.172 and 0.26 to 0.36 there). The openings are measured against
// these and not against the widths seen in the photo, which narrow as the head turns: with the head turned 45
// degrees and more the same resting face read as eyes 0.53 and mouth 0.03 instead of 0.30 and 0.01.
const double EYE_WIDTH = 0.162;
const double MOUTH_WIDTH = 0.294;

struct Point {
    double x, y;
};

double cross(const Point& o, const Point& a, const Point& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

// The outline round the points (Andrew's monotone chain), each corner once.
std::vector<Point> outline(std::vector<Point> p) {
    std::sort(p.begin(), p.end(), [](const Point& a, const Point& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    std::vector<Point> hull;
    for (int pass = 0; pass < 2; ++pass) {
        size_t start = hull.size();
        for (size_t i = 0; i < p.size(); ++i) {
            const Point& q = pass == 0 ? p[i] : p[p.size() - 1 - i];
            while (hull.size() >= start + 2 && cross(hull[hull.size() - 2], hull[hull.size() - 1], q) <= 0) hull.pop_back();
            hull.push_back(q);
        }
        hull.pop_back();    // the last point of this half is the first of the other
    }
    return hull;
}

double clamp01(double v) { return std::min(std::max(v, 0.0), 1.0); }

} // namespace

float avc_quality_score(float sharpness, float eyes_open, float mouth_open) {
    double eyes = clamp01((double(eyes_open) - 0.10) / 0.10);
    double mouth = clamp01((0.12 - double(mouth_open)) / 0.09);
    return float(double(sharpness) * (0.2 + 0.8 * eyes) * (0.5 + 0.5 * mouth));
}

int avc_best_photo(const avc_photo_quality* candidates, int count) {
    int best = -1;
    for (int i = 0; i < count; ++i)
        if (best < 0 || candidates[i].score > candidates[best].score) best = i;
    return best;
}

int avc_measure_photo(const unsigned char* pixels, int width, int height, int channels, const float* landmarks,
                      avc_photo_quality* quality, char* error, size_t error_size) {
    auto fail = [&](const std::string& message) {
        if (error && error_size > 0) {
            std::strncpy(error, message.c_str(), error_size - 1);
            error[error_size - 1] = '\0';
        }
        return 1;
    };
    if (!pixels || !landmarks || !quality) return fail("photo quality: the photo, its landmarks or the place for the result is missing");
    if (width < 1 || height < 1 || (channels != 1 && channels != 3 && channels != 4)) return fail("photo quality: the photo's size or channel count is not usable");

    auto at = [&](int i) { return Point{double(landmarks[2 * i]), double(landmarks[2 * i + 1])}; };
    auto distance = [&](int a, int b) { return std::hypot(at(a).x - at(b).x, at(a).y - at(b).y); };

    // Eyes and mouth, from the landmarks alone.
    double midline = distance(MIDLINE[0], MIDLINE[1]);
    if (!(midline > 0)) return fail("photo quality: the landmarks do not show a face");
    double eyes_open = (distance(LIDS[0][0], LIDS[0][1]) + distance(LIDS[1][0], LIDS[1][1])) / 2 / (EYE_WIDTH * midline);
    double mouth_open = distance(LIPS[0], LIPS[1]) / (MOUTH_WIDTH * midline);

    // The face's box in the photo.
    std::vector<Point> skin(SKIN_LANDMARKS);
    double left = at(0).x, right = left, top = at(0).y, bottom = top;
    for (int i = 0; i < SKIN_LANDMARKS; ++i) {
        skin[i] = at(i);
        left = std::min(left, skin[i].x); right = std::max(right, skin[i].x);
        top = std::min(top, skin[i].y); bottom = std::max(bottom, skin[i].y);
    }
    if (!std::isfinite(left) || !std::isfinite(right) || !std::isfinite(top) || !std::isfinite(bottom)) return fail("photo quality: a landmark is not a number");
    auto inside_photo = [](double v, int size) { return int(std::min(std::max(v, 0.0), double(size - 1))); };
    int x0 = inside_photo(std::floor(left), width), x1 = inside_photo(std::ceil(right), width);
    int y0 = inside_photo(std::floor(top), height), y1 = inside_photo(std::ceil(bottom), height);
    int box_w = x1 - x0 + 1, box_h = y1 - y0 + 1;
    if (box_w < 16 || box_h < 16) return fail("photo quality: the face is too small in the photo");

    // The box as a grid of cells, each the mean brightness of the pixels it covers; at most CELLS across.
    double step = std::max(1.0, double(box_w) / CELLS);
    int grid_w = int(std::floor(box_w / step)), grid_h = int(std::floor(box_h / step));
    auto edge = [&](int cell) { return int(std::floor(cell * step)); };
    std::vector<double> grid(size_t(grid_w) * grid_h);
    for (int j = 0; j < grid_h; ++j) {
        int ya = y0 + edge(j), yb = std::min(y0 + std::max(edge(j) + 1, edge(j + 1)), y1 + 1);
        for (int i = 0; i < grid_w; ++i) {
            int xa = x0 + edge(i), xb = std::min(x0 + std::max(edge(i) + 1, edge(i + 1)), x1 + 1);
            double sum = 0;
            for (int y = ya; y < yb; ++y) {
                const unsigned char* row = pixels + (size_t(y) * width + xa) * channels;
                for (int x = xa; x < xb; ++x, row += channels)
                    sum += channels == 1 ? double(row[0]) : 0.299 * row[0] + 0.587 * row[1] + 0.114 * row[2];
            }
            grid[size_t(j) * grid_w + i] = sum / (double(yb - ya) * (xb - xa));
        }
    }

    // Within the landmarks' outline: how strongly each cell differs from its four neighbours.
    std::vector<Point> hull = outline(skin);
    double detail = 0, brightness = 0;
    long cells = 0;
    for (int j = 1; j + 1 < grid_h; ++j) {
        for (int i = 1; i + 1 < grid_w; ++i) {
            Point centre{x0 + (i + 0.5) * step, y0 + (j + 0.5) * step};
            bool inside = true;
            for (size_t k = 0; k < hull.size() && inside; ++k) inside = cross(hull[k], hull[(k + 1) % hull.size()], centre) >= 0;
            if (!inside) continue;
            const double* g = &grid[size_t(j) * grid_w + i];
            double laplacian = g[-1] + g[1] + g[-grid_w] + g[grid_w] - 4 * g[0];
            detail += laplacian * laplacian;
            brightness += g[0];
            ++cells;
        }
    }
    if (cells < 100) return fail("photo quality: too little of the face lies inside the photo");
    double sharpness = 100 * std::sqrt(detail / cells) / std::max(brightness / cells, 1.0);

    quality->sharpness = float(sharpness);
    quality->eyes_open = float(eyes_open);
    quality->mouth_open = float(mouth_open);
    quality->score = avc_quality_score(quality->sharpness, quality->eyes_open, quality->mouth_open);
    quality->face_width = box_w;
    return 0;
}
