# peanuts-native: the launcher (SDL3 + Dear ImGui). Builds for aarch64 (the AppImage) and for the build machine (screenshots in CI).
cmake_minimum_required(VERSION 3.22)
project(peanuts_native_launcher CXX C)
set(IMGUI_DIR "" CACHE PATH "Dear ImGui sources")
set(STB_DIR "" CACHE PATH "stb (stb_image.h)")
set(SDL_PREFIX "" CACHE PATH "SDL3 install prefix")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(PNL_TEST_LAUNCHER "Build the headless regression test instead of the launcher" OFF)
set(ENTRY src/ui.cpp)
if(PNL_TEST_LAUNCHER)
  set(ENTRY ../tests/launcher.cpp)
  enable_testing()
  add_test(NAME launcher_navigation COMMAND peanuts-native)
endif()
add_executable(peanuts-native ${ENTRY} src/best.cpp src/sound.cpp src/core.cpp src/extras.cpp src/steam.cpp src/mii_render.cpp src/online.cpp src/rustendo.cpp src/gameupd.cpp src/companions.cpp src/kits.cpp src/gamefiles.cpp src/journal.cpp src/shelf.cpp src/mods.cpp src/pictures.cpp
  ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp ${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(peanuts-native PRIVATE src ${IMGUI_DIR} ${STB_DIR} ${SDL_PREFIX}/include)
target_link_directories(peanuts-native PRIVATE ${SDL_PREFIX}/lib)
target_compile_options(peanuts-native PRIVATE -O2 -g -Wall -Wno-unused-function)
target_compile_definitions(peanuts-native PRIVATE IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
# where the app looks for its updates (GitHub owner/repo): the repository that built it (ci/build.sh passes GITHUB_REPOSITORY), so a fork's AppImage keeps
# updating from that fork's releases; empty: core.cpp's default
set(PNL_UPDATE_REPO "" CACHE STRING "GitHub owner/repo the app takes its updates from")
if(PNL_UPDATE_REPO)
  target_compile_definitions(peanuts-native PRIVATE PNL_UPDATE_REPO="${PNL_UPDATE_REPO}")
endif()
target_link_libraries(peanuts-native PRIVATE SDL3 pthread dl)
target_link_options(peanuts-native PRIVATE -Wl,-rpath,$ORIGIN/../lib)

# Headless test of the library scan (tests/library.cpp): configure a separate build directory with -DPNL_TEST_LIBRARY=ON, then run ctest
option(PNL_TEST_LIBRARY "Also build the headless library scan test" OFF)
if(PNL_TEST_LIBRARY)
  enable_testing()
  add_executable(pnl-library-test ../tests/library.cpp src/best.cpp src/sound.cpp src/core.cpp src/extras.cpp src/steam.cpp src/mii_render.cpp src/online.cpp src/rustendo.cpp src/gameupd.cpp src/companions.cpp src/kits.cpp src/gamefiles.cpp src/journal.cpp src/shelf.cpp src/mods.cpp src/pictures.cpp
    ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp ${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
  target_include_directories(pnl-library-test PRIVATE src ${IMGUI_DIR} ${STB_DIR} ${SDL_PREFIX}/include)
  target_link_directories(pnl-library-test PRIVATE ${SDL_PREFIX}/lib)
  target_compile_options(pnl-library-test PRIVATE -O2 -g -Wall -Wno-unused-function)
  target_compile_definitions(pnl-library-test PRIVATE IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
  target_link_libraries(pnl-library-test PRIVATE SDL3 pthread dl)
  add_test(NAME launcher_library COMMAND pnl-library-test)
endif()
