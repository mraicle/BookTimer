cmake_minimum_required(VERSION 3.24)
project(BookTimerSetupTest LANGUAGES CXX)

include(FetchContent)

set(CROW_BUILD_EXAMPLES OFF)
set(CROW_BUILD_TESTS OFF)
set(CROW_ENABLE_SSL OFF)
set(CROW_ENABLE_COMPRESSION OFF)
set(CROW_USE_BOOST OFF)

FetchContent_Declare(
    Crow
    GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
    GIT_TAG v1.3.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(Crow)

find_package(SQLite3 REQUIRED)

add_executable(booktimer_setup_test main.cpp)
target_compile_features(booktimer_setup_test PRIVATE cxx_std_17)
set_target_properties(booktimer_setup_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_definitions(booktimer_setup_test PRIVATE CROW_DISABLE_STATIC_DIR)
target_link_libraries(booktimer_setup_test PRIVATE Crow::Crow)
if(TARGET SQLite3::SQLite3)
    target_link_libraries(booktimer_setup_test PRIVATE SQLite3::SQLite3)
else()
    target_link_libraries(booktimer_setup_test PRIVATE SQLite::SQLite3)
endif()

if(WIN32)
    target_link_libraries(booktimer_setup_test PRIVATE ws2_32 mswsock)
endif()
