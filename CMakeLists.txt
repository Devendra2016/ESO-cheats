cmake_minimum_required(VERSION 3.20)
project(keen_carson LANGUAGES CXX C ASM_MASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------- FetchContent: ImGui (docking) + nlohmann/json ----------
include(FetchContent)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        docking
)
FetchContent_MakeAvailable(imgui)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

# ImGui doesn't ship a CMakeLists — build it as a static lib
set(IMGUI_DIR ${imgui_SOURCE_DIR})
add_library(imgui_lib STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
)
target_include_directories(imgui_lib PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

# ---------- Core sources (shared between overlay and internal) ----------
set(CORE_SOURCES
    src/core/process.cpp
    src/core/pattern.cpp
    src/core/config.cpp
)

set(SECURITY_SOURCES
    src/security/syscalls.cpp
    src/security/hash_imports.cpp
    src/security/anti_debug.cpp
)

set(INPUT_SOURCES
    src/input/input_manager.cpp
)

set(MODULE_SOURCES
    src/modules/auto_defense.cpp
    src/modules/camera.cpp
    src/modules/combat_bot.cpp
    src/modules/esp.cpp
    src/modules/gcd_tweak.cpp
    src/modules/map_reveal.cpp
    src/modules/speed_hack.cpp
    src/modules/teleport.cpp
)

# ---------- Target 1: eso_overlay (external overlay executable) ----------
add_executable(eso_overlay
    src/overlay/main.cpp
    src/overlay/menu.cpp
    src/overlay/overlay.cpp
    src/internal/mapper.cpp
    ${CORE_SOURCES}
    ${SECURITY_SOURCES}
    ${INPUT_SOURCES}
    ${MODULE_SOURCES}
)
target_include_directories(eso_overlay PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(eso_overlay PRIVATE
    imgui_lib
    nlohmann_json::nlohmann_json
    d3d11
    dxgi
    dwmapi
    ntdll
)
target_compile_definitions(eso_overlay PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    KEEN_EXTERNAL=1
)

# ---------- Target 2: eso_internal (manual-mapped DLL, no CRT) ----------
add_library(eso_internal SHARED
    src/internal/dllmain.cpp
    src/internal/stub.cpp
    ${SECURITY_SOURCES}
)
target_include_directories(eso_internal PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(eso_internal PRIVATE
    nlohmann_json::nlohmann_json
)
target_compile_definitions(eso_internal PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    KEEN_INTERNAL=1
)
# No CRT: disable default libs, set custom entry point
set_target_properties(eso_internal PROPERTIES
    LINK_FLAGS "/NODEFAULTLIB /ENTRY:DllEntry"
)
