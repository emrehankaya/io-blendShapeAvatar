// Fewer triangles for a mesh, for tools/thin_hair.py: meshoptimizer's simplifier (MIT; it comes with the Filament SDK,
// assets/filament, without its header). It only leaves vertices out, so each one kept keeps its place, its texture
// coordinates and all else it has; vertices that share a place (a seam of the texture) stay together.
//   thin_mesh <in> <out> <triangles wanted> <largest error, a share of the mesh's size>
// in: int32 vertices, int32 indices, float32 x 3 a vertex, uint32 indices. out: uint32 indices. Prints the error reached.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" size_t meshopt_simplify(unsigned int* out, const unsigned int* indices, size_t indexCount, const float* positions, size_t vertexCount,
                                   size_t stride, size_t wanted, float error, unsigned int options, float* reached);

int main(int argc, char** argv) {
    if (argc < 5) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    int32_t head[2];
    if (!f || std::fread(head, 4, 2, f) != 2) return 1;
    std::vector<float> place((size_t) head[0] * 3);
    std::vector<unsigned int> index((size_t) head[1]), out(index.size());
    if (std::fread(place.data(), 4, place.size(), f) != place.size() || std::fread(index.data(), 4, index.size(), f) != index.size()) return 1;
    std::fclose(f);
    float reached = 0;
    out.resize(meshopt_simplify(out.data(), index.data(), index.size(), place.data(), place.size() / 3, 12, (size_t) std::atoll(argv[3]) * 3, (float) std::atof(argv[4]), 0, &reached));
    f = std::fopen(argv[2], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 4, out.size(), f);
    std::fclose(f);
    std::printf("%zu %.6f\n", out.size() / 3, reached);
}
