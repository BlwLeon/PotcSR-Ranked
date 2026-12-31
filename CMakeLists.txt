cmake_minimum_required(VERSION 3.25)
project(potcsr VERSION 0.6.0 LANGUAGES CXX)
set(POTCSR_VERSION_NAME "0.6.0-beta")  # what players see

set(POTCSR_REPOSITORY "BlwLeon/PotcSR-Ranked" CACHE STRING "owner/name on GitHub, where the mod looks for updates. Empty: it does not")

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32 bit, build with MSVC for x86")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(imgui CONFIG REQUIRED)
find_package(minhook CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(potcsr_options INTERFACE)
target_compile_options(potcsr_options INTERFACE /W4 /WX /permissive- /utf-8 /EHsc)
# The same compiler makes the same file again: no time stamps and no folder names in the DLL
cmake_path(NATIVE_PATH CMAKE_SOURCE_DIR POTCSR_FOLDER)
add_compile_options(/Brepro "/d1trimfile:${POTCSR_FOLDER}\\")
add_link_options(/Brepro /PDBALTPATH:%_PDB%)
set(CMAKE_SHARED_LINKER_FLAGS_RELWITHDEBINFO "/debug /INCREMENTAL:NO /OPT:REF")  # the default adds a jump table and leftovers
target_compile_definitions(potcsr_options INTERFACE
  WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE POTCSR_VERSION="${POTCSR_VERSION_NAME}" POTCSR_REPOSITORY="${POTCSR_REPOSITORY}")

add_library(potcsr_core STATIC
  src/core/language.cpp
  src/core/log.cpp
  src/core/options.cpp
  src/core/sha256.cpp
  src/update/release.cpp)
target_include_directories(potcsr_core PUBLIC src)
target_link_libraries(potcsr_core PUBLIC potcsr_options bcrypt PRIVATE nlohmann_json::nlohmann_json)

# Rules of a match, without the game
add_library(potcsr_match STATIC
  src/config/config.cpp
  src/match/levels.cpp
  src/match/match.cpp
  src/match/protocol.cpp
  src/match/queue.cpp
  src/match/room.cpp
  src/match/rules.cpp
  src/match/simulated.cpp
  src/stats/history.cpp)
target_include_directories(potcsr_match PUBLIC src)
target_link_libraries(potcsr_match PUBLIC potcsr_options ws2_32 PRIVATE nlohmann_json::nlohmann_json)

# One DLL. The game loads it as its XInput library.
add_library(potcsr SHARED
  src/dllmain.cpp
  src/core/crash.cpp
  src/game/blocks.cpp
  src/game/display.cpp
  src/game/extras.cpp
  src/game/frame.cpp
  src/game/game.cpp
  src/game/import.cpp
  src/game/font.cpp
  src/game/menus.cpp
  src/game/pad.cpp
  src/game/save_redirect.cpp
  src/game/sound.cpp
  src/game/watch.cpp
  src/net/steam.cpp
  src/ranked/session.cpp
  src/steam/steam.cpp
  src/ui/avatars.cpp
  src/ui/config_window.cpp
  src/ui/sound.cpp
  src/ui/overlay.cpp
  src/ui/renderer.cpp
  src/update/update.cpp
  src/proxy/xinput_proxy.cpp
  src/proxy/xinput_proxy.def)
set_target_properties(potcsr PROPERTIES OUTPUT_NAME XINPUT1_3)
target_include_directories(potcsr SYSTEM PRIVATE third_party/gamenetworkingsockets)
target_link_libraries(potcsr PRIVATE potcsr_core potcsr_match imgui::imgui minhook::minhook nlohmann_json::nlohmann_json ws2_32 winmm dbghelp d3d9 dinput8 dxguid winhttp shell32)
# An old PDB would be updated and get another number, which is also in the DLL
add_custom_command(TARGET potcsr PRE_LINK COMMAND "${CMAKE_COMMAND}" -E rm -f "$<TARGET_PDB_FILE:potcsr>")
