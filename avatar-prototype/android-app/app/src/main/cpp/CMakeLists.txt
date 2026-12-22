cmake_minimum_required(VERSION 3.22.1)
project(avatarproto LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Shared with the iOS app and the Mac tools: the fitting core and the Filament renderer.
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)
set(CORE ${ROOT}/core)
set(FILAMENT ${ROOT}/assets/filament-android/filament)      # Filament's native Android package, v1.81.0

add_library(avatarproto SHARED
        native.cpp
        libcxx_shim.cpp
        ${CORE}/src/avatar_core.cpp
        ${CORE}/src/fixture.cpp
        ${CORE}/src/texture.cpp
        ${CORE}/src/avatar.cpp
        ${CORE}/src/skin_grain.cpp
        ${CORE}/src/hair.cpp
        ${CORE}/src/capture.cpp
        ${CORE}/src/speech.cpp
        ${CORE}/src/control.cpp
        ${CORE}/src/quality.cpp
        ${CORE}/src/film.cpp
        ${CORE}/src/head_cameras.cpp
        ${CORE}/src/head_scan.cpp
        ${CORE}/src/head_make.cpp
        ${CORE}/src/head_track.cpp
        ${CORE}/src/head_hair.cpp
        ${ROOT}/filament_renderer/avatar_renderer.cpp)
target_include_directories(avatarproto PRIVATE ${CORE}/include ${CORE}/src ${ROOT}/filament_renderer ${FILAMENT}/include)
target_compile_options(avatarproto PRIVATE -O2)
set_source_files_properties(${CORE}/src/head_cameras.cpp ${CORE}/src/head_scan.cpp ${CORE}/src/head_make.cpp ${CORE}/src/head_track.cpp ${CORE}/src/head_hair.cpp PROPERTIES COMPILE_OPTIONS "-O3")

set(FILAMENT_LIBS filament backend bluevk filabridge filaflat utils geometry smol-v ibl ktxreader image basis_transcoder
        zstd perfetto abseil mikktspace)
foreach(name ${FILAMENT_LIBS})
    add_library(fila_${name} STATIC IMPORTED)
    set_target_properties(fila_${name} PROPERTIES IMPORTED_LOCATION ${FILAMENT}/lib/${ANDROID_ABI}/lib${name}.a)
    list(APPEND FILAMENT_TARGETS fila_${name})
endforeach()
# The libraries refer to each other in both directions, so let the linker go round them.
target_link_libraries(avatarproto -Wl,--start-group ${FILAMENT_TARGETS} -Wl,--end-group GLESv3 EGL android jnigraphics log)
