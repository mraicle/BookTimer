cmake_minimum_required(VERSION 3.24)
project(BookTimerConsole VERSION 1.0.0 LANGUAGES CXX)

option(BOOKTIMER_CONSOLE_PORTABLE "Link GCC runtimes into the Windows executable" OFF)
if(BOOKTIMER_CONSOLE_PORTABLE AND (NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8))
  message(FATAL_ERROR "The portable build requires the MinGW-w64 UCRT64 toolchain.")
endif()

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

find_package(SQLite3 3.54.1 EXACT REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Sodium REQUIRED IMPORTED_TARGET libsodium=1.0.22)
if(TARGET SQLite3::SQLite3)
  set(console_sqlite SQLite3::SQLite3)
else()
  set(console_sqlite SQLite::SQLite3)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/schema.sql" "${CMAKE_CURRENT_SOURCE_DIR}/src/schema_c3.sql")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/schema.sql" CONSOLE_SCHEMA)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/schema_c3.sql" CONSOLE_SCHEMA_C3)
configure_file(src/schema.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/schema.hpp" @ONLY)

add_library(console-store src/state.cpp src/schedule.cpp src/store.cpp)
target_include_directories(console-store PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(console-store PUBLIC cxx_std_20)
set_target_properties(console-store PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(console-store PUBLIC ${console_sqlite} PkgConfig::Sodium)

add_executable(booktimer-console
  src/main.cpp
  src/async_store.cpp
  src/animation.cpp
  src/artwork.cpp
  src/ui.cpp
  src/student.cpp
  src/provider.cpp
)
target_compile_features(booktimer-console PRIVATE cxx_std_20)
set_target_properties(booktimer-console PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(booktimer-console PRIVATE console-store ftxui::component ftxui::dom ftxui::screen)
if(MSVC)
  target_compile_options(booktimer-console PRIVATE /W4 /utf-8)
  target_compile_options(console-store PRIVATE /W4 /utf-8)
else()
  target_compile_options(booktimer-console PRIVATE -Wall -Wextra -Wpedantic)
  target_compile_options(console-store PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(MINGW)
  target_link_options(booktimer-console PRIVATE -municode)
endif()
if(BOOKTIMER_CONSOLE_PORTABLE)
  target_link_options(booktimer-console PRIVATE -static -static-libgcc -static-libstdc++)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(console-model-test tests/model_test.cpp)
  target_link_libraries(console-model-test PRIVATE console-store)
  set_target_properties(console-model-test PROPERTIES CXX_EXTENSIONS OFF)
  add_test(NAME console-model COMMAND console-model-test "${CMAKE_CURRENT_BINARY_DIR}")
  set_tests_properties(console-model PROPERTIES TIMEOUT 45)
  if(WIN32 AND MINGW)
    add_executable(console-test-mouse tests/windows_mouse.cpp)
    target_link_options(console-test-mouse PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
endif()
