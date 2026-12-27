cmake_minimum_required(VERSION 3.24)
project(obs-plexus-glow VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")

set(OBS_DEPS_DIR "${CMAKE_SOURCE_DIR}/.deps/obs" CACHE PATH "OBS 33 headers and import libs")
set(RUST_STATIC_LIB "${CMAKE_SOURCE_DIR}/target/x86_64-pc-windows-msvc/release/obs_glow_ffi.lib" CACHE FILEPATH "Rust staticlib")

add_library(obs-plexus-glow MODULE
    src/GlowCommon.cpp
    src/SourceControlsFilter.cpp
    src/SceneLightSource.cpp
    src/AtmosphereSource.cpp
    src/ScenePlan.cpp
    src/CompositorRenderer.cpp
    src/StudioEnvironment.cpp
    src/GlowCompositorFilter.cpp
    src/plugin-main.cpp
)

target_include_directories(obs-plexus-glow PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/src"
    "${OBS_DEPS_DIR}/include"
)

if(MSVC)
    target_compile_options(obs-plexus-glow PRIVATE /W3 /permissive- /utf-8 /EHsc)
    target_link_options(obs-plexus-glow PRIVATE
        /NODEFAULTLIB:LIBCMT
        /NODEFAULTLIB:LIBCMTD
    )
endif()

target_link_libraries(obs-plexus-glow PRIVATE
    "${RUST_STATIC_LIB}"
    "${OBS_DEPS_DIR}/lib/obs.lib"
    ws2_32
    userenv
    bcrypt
    ntdll
    advapi32
    gdi32
    shell32
    synchronization
)

set_target_properties(obs-plexus-glow PROPERTIES
    OUTPUT_NAME "obs-plexus-glow"
    PREFIX ""
)

# Headless real-D3D11 libobs verifier (never bundled into release ZIP/installer).
add_executable(glow_check
    tools/glow_check.cpp
)

target_include_directories(glow_check PRIVATE
    "${OBS_DEPS_DIR}/include"
    "${CMAKE_SOURCE_DIR}/include"
)

if(MSVC)
    target_compile_options(glow_check PRIVATE /W3 /permissive- /utf-8 /EHsc)
    target_link_options(glow_check PRIVATE
        /NODEFAULTLIB:LIBCMT
        /NODEFAULTLIB:LIBCMTD
    )
endif()

target_link_libraries(glow_check PRIVATE
    "${RUST_STATIC_LIB}"
    "${OBS_DEPS_DIR}/lib/obs.lib"
    ws2_32
    userenv
    bcrypt
    ntdll
    advapi32
    gdi32
    shell32
    synchronization
)
