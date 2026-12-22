// The head's surface from a pack of views (tools/scan_pack.py writes one), for trying avatar_core_scan.h on the Mac:
//   scan_cli <views.pack> <mesh.pack> [neighbours iterations window agree grid threads] [debug folder]
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "avatar_core_scan.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "usage: scan_cli <views.pack> <mesh.pack> [options]\n"), 2;
    try {
        avc::Pack in = avc::read_pack(argv[1]);
        const avc::Array &rgb = in.at("rgb"), &mask = in.at("mask"), &K = in.at("K"), &pose = in.at("pose");
        const int count = int(rgb.shape[0]), h = int(rgb.shape[1]), w = int(rgb.shape[2]);
        std::vector<avc_scan_view> views(count);
        for (int k = 0; k < count; ++k) {
            avc_scan_view& v = views[k];
            v.rgb = rgb.u8() + size_t(k) * h * w * 3; v.mask = mask.u8() + size_t(k) * h * w;
            v.width = w; v.height = h;
            const float* q = K.f32() + 4 * k;
            v.fx = q[0]; v.fy = q[1]; v.cx = q[2]; v.cy = q[3];
            const float* p = pose.f32() + 12 * k;
            for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) v.R[3 * i + j] = p[4 * i + j]; v.t[i] = p[4 * i + 3]; }
        }
        avc_scan_options o = avc_scan_default_options();
        int* fields[6] = {&o.neighbours, &o.iterations, &o.window, &o.agree, &o.grid, &o.threads};
        for (int i = 0; i < 6 && i + 3 < argc; ++i) *fields[i] = std::atoi(argv[i + 3]);
        avc_scan_mesh m = {};
        char error[256] = "";
        if (avc_scan_head(views.data(), count, &o, &m, argc > 9 ? argv[9] : nullptr, error, sizeof(error)) != 0) return std::fprintf(stderr, "error: %s\n", error), 1;
        std::printf("%d views %dx%d: depth %.1f s, check %.1f s, grid %.1f s, mesh %.1f s; %.0f%% of the pixels kept; %d vertices, %d triangles, cell %.5f\n", count, w, h,
                    m.seconds_depth, m.seconds_check, m.seconds_fuse, m.seconds_mesh, m.kept * 100, m.vertex_count, m.triangle_count, m.cell);
        avc::Pack out;
        out["positions"] = avc::make_f32({uint32_t(m.vertex_count), 3}, m.positions);
        out["normals"] = avc::make_f32({uint32_t(m.vertex_count), 3}, m.normals);
        std::vector<float> colour(size_t(m.vertex_count) * 3), tri(size_t(m.triangle_count) * 3);
        for (size_t i = 0; i < colour.size(); ++i) colour[i] = m.colors[i];
        for (size_t i = 0; i < tri.size(); ++i) tri[i] = float(m.triangles[i]);
        out["colors"] = avc::make_f32({uint32_t(m.vertex_count), 3}, colour.data());
        out["triangles"] = avc::make_f32({uint32_t(m.triangle_count), 3}, tri.data());
        avc::write_pack(argv[2], out);
        avc_scan_mesh_free(&m);
    } catch (const std::exception& e) {
        return std::fprintf(stderr, "error: %s\n", e.what()), 1;
    }
}
