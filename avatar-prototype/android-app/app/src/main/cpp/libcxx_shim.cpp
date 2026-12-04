// Filament's prebuilt Android libraries (v1.81.0) were compiled with clang 21, whose C++
// standard library hashes strings through an out-of-line function, std::__hash_memory. The
// NDKs installed on this Mac (up to r29, clang 20) do not have that function yet, so linking
// fails with one undefined symbol. This file supplies it, with the same algorithm the NDK's
// own headers use inline. Delete it once the project builds with an NDK based on clang 21 or
// newer (install it in Android Studio and raise ndkVersion in app/build.gradle.kts).
#include <cstddef>
#include <functional>

namespace std {
inline namespace __ndk1 {
__attribute__((visibility("default"))) size_t __hash_memory(const void* data, size_t size) noexcept {
    return __murmur2_or_cityhash<size_t>()(data, size);
}
} // namespace __ndk1
} // namespace std
