// Reader/writer for the "AVPK" array container (see avatarproto/pack.py).
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace avc {

struct Array {
    int type = 0; // 0 float32, 1 int32, 2 uint8
    std::vector<uint32_t> shape;
    std::vector<uint8_t> data;

    size_t count() const {
        size_t n = 1;
        for (uint32_t s : shape) n *= s;
        return n;
    }
    const float* f32() const { return reinterpret_cast<const float*>(data.data()); }
    const int32_t* i32() const { return reinterpret_cast<const int32_t*>(data.data()); }
    const uint8_t* u8() const { return data.data(); }
};

using Pack = std::map<std::string, Array>;

inline Pack read_pack(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    auto need = [&](void* dst, size_t n) {
        if (std::fread(dst, 1, n, f) != n) {
            std::fclose(f);
            throw std::runtime_error("truncated file: " + path);
        }
    };
    char magic[4];
    need(magic, 4);
    if (std::memcmp(magic, "AVPK", 4) != 0) {
        std::fclose(f);
        throw std::runtime_error("not a pack file: " + path);
    }
    uint32_t count;
    need(&count, 4);
    Pack out;
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t len;
        need(&len, 2);
        std::string name(len, '\0');
        need(name.data(), len);
        uint8_t type, ndim;
        need(&type, 1);
        need(&ndim, 1);
        Array a;
        a.type = type;
        a.shape.resize(ndim);
        need(a.shape.data(), 4 * size_t(ndim));
        a.data.resize(a.count() * (type == 2 ? 1 : 4));
        need(a.data.data(), a.data.size());
        out.emplace(std::move(name), std::move(a));
    }
    std::fclose(f);
    return out;
}

inline Array make_f32(const std::vector<uint32_t>& shape, const float* values) {
    Array a;
    a.type = 0;
    a.shape = shape;
    a.data.resize(a.count() * 4);
    std::memcpy(a.data.data(), values, a.data.size());
    return a;
}

inline void write_pack(const std::string& path, const Pack& pack) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot write " + path);
    uint32_t count = uint32_t(pack.size());
    std::fwrite("AVPK", 1, 4, f);
    std::fwrite(&count, 4, 1, f);
    for (const auto& [name, a] : pack) {
        uint16_t len = uint16_t(name.size());
        uint8_t type = uint8_t(a.type), ndim = uint8_t(a.shape.size());
        std::fwrite(&len, 2, 1, f);
        std::fwrite(name.data(), 1, len, f);
        std::fwrite(&type, 1, 1, f);
        std::fwrite(&ndim, 1, 1, f);
        std::fwrite(a.shape.data(), 4, ndim, f);
        std::fwrite(a.data.data(), 1, a.data.size(), f);
    }
    std::fclose(f);
}

} // namespace avc
