cmake_minimum_required(VERSION 3.24)
project(BookTimerConsole VERSION 0.1.0 LANGUAGES CXX)

include(FetchContent)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
if(WIN32)
  find_package(Git REQUIRED)
  set(ftxui_windows_mouse
    PATCH_COMMAND ${CMAKE_COMMAND}
      "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
      "-DMOUSE_PATCH=${CMAKE_CURRENT_SOURCE_DIR}/cmake/ftxui-windows-mouse.patch"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ApplyMousePatch.cmake"
  )
endif()
FetchContent_Declare(ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
  GIT_TAG f921fad208912747c17d129a8ef75ec7624b6eec # v7.0.3
  ${ftxui_windows_mouse}
)
FetchContent_MakeAvailable(ftxui)

add_executable(booktimer-console
  src/main.cpp
  src/state.cpp
  src/schedule.cpp
  src/animation.cpp
  src/artwork.cpp
  src/ui.cpp
  src/student.cpp
  src/provider.cpp
)
target_compile_features(booktimer-console PRIVATE cxx_std_20)
set_target_properties(booktimer-console PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(booktimer-console PRIVATE ftxui::component ftxui::dom ftxui::screen)
if(MSVC)
  target_compile_options(booktimer-console PRIVATE /W4 /utf-8)
else()
  target_compile_options(booktimer-console PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(console-model-test tests/model_test.cpp src/state.cpp src/schedule.cpp)
  target_include_directories(console-model-test PRIVATE src)
  target_compile_features(console-model-test PRIVATE cxx_std_20)
  set_target_properties(console-model-test PROPERTIES CXX_EXTENSIONS OFF)
  add_test(NAME console-model COMMAND console-model-test)
endif()
