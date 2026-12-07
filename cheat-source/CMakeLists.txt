cmake_minimum_required(VERSION 3.24)
project(gta6_cheat_menu LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static MSVC runtime, as the SDK requires of mods: the title's older runtime DLLs cannot break it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The SDK's C header and install script, at a pinned commit. It is only downloaded, not built:
# this project builds the mod. The host comes from a release zip or from building gta6-mod-sdk,
# at this commit or later: the menu needs its game and menu APIs.
# To build against a local SDK checkout instead: -DFETCHCONTENT_SOURCE_DIR_GTA6_MOD_SDK=<path>
include(FetchContent)
FetchContent_Declare(
    gta6_mod_sdk
    GIT_REPOSITORY https://github.com/KillianG/gta6-mod-sdk.git
    GIT_TAG 0f89a9a4c01d631e142d4f8b96552a7c274fbbcb
    # No CMakeLists.txt in this folder, so FetchContent_MakeAvailable only downloads the SDK.
    SOURCE_SUBDIR include
)
FetchContent_MakeAvailable(gta6_mod_sdk)

add_library(cheat_menu_mod SHARED src/mod.cpp)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION.txt" trainer_default_version LIMIT_COUNT 1)
set(TRAINER_VERSION "${trainer_default_version}" CACHE STRING "Trainer release version")
target_include_directories(cheat_menu_mod PRIVATE "${gta6_mod_sdk_SOURCE_DIR}/include")
target_compile_definitions(cheat_menu_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX TRAINER_VERSION="${TRAINER_VERSION}")
target_compile_options(cheat_menu_mod PRIVATE /W4 /EHsc /utf-8) # vehicle_names.h holds UTF-8 text
set_target_properties(cheat_menu_mod PROPERTIES OUTPUT_NAME "GTA6ViceTrainer")

# Same settings as the SDK: each build installs the mod into the folder the SDK host loads mods
# from, also while the game runs (press F9 in game to hot reload).
file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}" gta6_local_app_data)
set(GTA6_MOD_SDK_DEPLOY_DIR "${gta6_local_app_data}/darner/mods" CACHE PATH "Darner's mods folder")
option(GTA6_MOD_SDK_DEPLOY "Install the mod into GTA6_MOD_SDK_DEPLOY_DIR/gta6-mod-sdk after each build" ON)

if(GTA6_MOD_SDK_DEPLOY)
    add_custom_command(TARGET cheat_menu_mod POST_BUILD
        COMMAND ${CMAKE_COMMAND} "-DSRC=$<TARGET_FILE:cheat_menu_mod>"
            "-DDST=${GTA6_MOD_SDK_DEPLOY_DIR}/gta6-mod-sdk/$<TARGET_FILE_NAME:cheat_menu_mod>"
            -P "${gta6_mod_sdk_SOURCE_DIR}/cmake/deploy.cmake"
        VERBATIM)
endif()
