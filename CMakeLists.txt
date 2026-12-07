cmake_minimum_required(VERSION 3.24)
project(BookTimer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
set(CROW_BUILD_EXAMPLES OFF)
set(CROW_BUILD_TESTS OFF)
set(CROW_ENABLE_SSL OFF)
set(CROW_ENABLE_COMPRESSION OFF)
set(CROW_USE_BOOST OFF)
FetchContent_Declare(Crow
    GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
    GIT_TAG v1.3.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(Crow)

# Crow 1.3.5 buffers request bodies before dispatch. Add a transport ceiling
# to the generated include without modifying the separate Phase 0 checkout.
FetchContent_GetProperties(Crow SOURCE_DIR booktimer_crow_source)
set(booktimer_crow_parser "${booktimer_crow_source}/include/crow/parser.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${booktimer_crow_parser}")
file(READ "${booktimer_crow_parser}" crow_parser_source)
string(REPLACE "self->req.body.insert(self->req.body.end(), at, at + length);"
    "if (length > 6'000'000 - self->req.body.size()) return 1;\n            self->req.body.insert(self->req.body.end(), at, at + length);"
    bounded_crow_parser "${crow_parser_source}")
if(bounded_crow_parser STREQUAL crow_parser_source)
    message(FATAL_ERROR "Verify BookTimer's request-body limit against this Crow parser.")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/crow/parser.h" CONTENT "${bounded_crow_parser}" @ONLY)
configure_file("${booktimer_crow_source}/include/crow.h" generated/crow.h COPYONLY)

find_package(SQLite3 3.37 REQUIRED)
find_package(PNG 1.6.59 EXACT REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Sodium REQUIRED IMPORTED_TARGET libsodium=1.0.22)
if(TARGET SQLite3::SQLite3)
    set(SQLITE_TARGET SQLite3::SQLite3)
else()
    set(SQLITE_TARGET SQLite::SQLite3)
endif()

# Compile reviewed frontend assets into the executable. Book covers have a separate authenticated route.
function(read_booktimer_file variable file)
    set(path "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(READ "${path}" content)
    set("${variable}" "${content}" PARENT_SCOPE)
endfunction()

read_booktimer_file(initial_schema database/migrations/001_initial.sql)
read_booktimer_file(auth_schema database/migrations/002_auth.sql)
read_booktimer_file(orders_schema database/migrations/003_orders.sql)
read_booktimer_file(management_schema database/migrations/004_management.sql)
read_booktimer_file(tokens_css frontend/shared/tokens.css)
read_booktimer_file(components_css frontend/shared/components.css)
read_booktimer_file(layout_css frontend/shared/layout.css)
read_booktimer_file(book_illustration_css frontend/shared/book-illustration.css)
read_booktimer_file(auth_css frontend/auth/auth.css)
read_booktimer_file(theme_js frontend/shared/theme.js)
read_booktimer_file(components_js frontend/shared/components.js)
read_booktimer_file(api_js frontend/live/api.js)
read_booktimer_file(portal_services_js frontend/live/portal-services.js)
read_booktimer_file(portal_services_css frontend/live/portal-services.css)
read_booktimer_file(live_auth_js frontend/live/auth.js)
read_booktimer_file(provider_html frontend/live/management.html)
read_booktimer_file(management_css frontend/provider/management.css)
read_booktimer_file(management_views_js frontend/provider/management-views.js)
read_booktimer_file(management_panels_js frontend/live/management-panels.js)
read_booktimer_file(live_management_js frontend/live/management.js)
read_booktimer_file(student_html frontend/live/student.html)
read_booktimer_file(student_css frontend/student/student.css)
read_booktimer_file(student_views_js frontend/student/student-views.js)
read_booktimer_file(student_data_js frontend/live/student-data.js)
read_booktimer_file(live_student_js frontend/live/student.js)

function(booktimer_auth_page output mode page_title)
    read_booktimer_file(auth_content "frontend/live/${mode}-form.html")
    set(path "${CMAKE_CURRENT_BINARY_DIR}/generated/live-${mode}.html")
    configure_file(frontend/live/auth.html.in "${path}" @ONLY)
    file(READ "${path}" html)
    set("${output}" "${html}" PARENT_SCOPE)
endfunction()
booktimer_auth_page(login_html login "Sign in")
booktimer_auth_page(register_html register "Student registration")
booktimer_auth_page(activate_html activate "Activate Provider account")

configure_file(backend/database/migrations.hpp.in generated/migrations.hpp @ONLY)
configure_file(backend/http/assets.hpp.in generated/assets.hpp @ONLY)

add_library(booktimer_database backend/database/database.cpp backend/database/migrations.cpp)
target_include_directories(booktimer_database PUBLIC backend PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(booktimer_database PUBLIC ${SQLITE_TARGET})

add_library(booktimer_notifications backend/notifications/notifications.cpp)
target_link_libraries(booktimer_notifications PUBLIC booktimer_database)

add_library(booktimer_auth backend/auth/security.cpp backend/auth/accounts.cpp)
target_link_libraries(booktimer_auth PUBLIC booktimer_notifications PkgConfig::Sodium)

add_library(booktimer_scheduler backend/scheduler/schedule.cpp)
target_include_directories(booktimer_scheduler PUBLIC backend)
target_compile_features(booktimer_scheduler PUBLIC cxx_std_20)

add_executable(booktimer backend/main.cpp backend/config.cpp backend/auth/provision.cpp
    backend/catalog/books.cpp backend/catalog/covers.cpp backend/http/routes.cpp backend/http/auth_routes.cpp
    backend/http/request_support.cpp backend/http/page_routes.cpp backend/http/catalog_routes.cpp backend/http/study_plan_routes.cpp
    backend/scheduler/study_plans.cpp backend/orders/orders.cpp backend/orders/pickups.cpp backend/http/order_routes.cpp
    backend/auth/staff.cpp backend/management/management.cpp backend/http/service_support.cpp
    backend/http/staff_routes.cpp backend/http/notification_routes.cpp backend/http/management_routes.cpp)
target_include_directories(booktimer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(booktimer PRIVATE CROW_DISABLE_STATIC_DIR)
target_link_libraries(booktimer PRIVATE booktimer_auth booktimer_scheduler Crow::Crow PNG::PNG)
if(WIN32)
    target_sources(booktimer PRIVATE backend/maintenance/windows.cpp)
    target_compile_definitions(booktimer PRIVATE BOOKTIMER_APPLICATION_VERSION="1.0.0-local")
    target_link_libraries(booktimer PRIVATE ws2_32 mswsock)
endif()

option(BOOKTIMER_WINDOWS_PORTABLE "Build the launcher for the Windows x64 portable package" OFF)
if(BOOKTIMER_WINDOWS_PORTABLE)
    if(NOT WIN32 OR NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The portable release uses the MSYS2 UCRT64 toolchain.")
    endif()
    add_executable(booktimer-launcher packaging/windows/launcher.cpp)
    target_link_libraries(booktimer-launcher PRIVATE iphlpapi shell32 winhttp ws2_32)
    target_link_options(booktimer PRIVATE -Wl,--no-insert-timestamp)
    target_link_options(booktimer-launcher PRIVATE -Wl,--no-insert-timestamp)
    configure_file("${booktimer_crow_source}/LICENSE" generated/Crow-LICENSE.txt COPYONLY)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(booktimer_database_test tests/database_test.cpp)
    target_link_libraries(booktimer_database_test PRIVATE booktimer_database)
    add_test(NAME database_foundation COMMAND booktimer_database_test)
    add_executable(booktimer_auth_test tests/auth_test.cpp)
    target_link_libraries(booktimer_auth_test PRIVATE booktimer_auth)
    add_test(NAME authentication_security COMMAND booktimer_auth_test)
    add_executable(booktimer_scheduler_test tests/scheduler_test.cpp)
    target_link_libraries(booktimer_scheduler_test PRIVATE booktimer_scheduler)
    add_test(NAME scheduling_engine COMMAND booktimer_scheduler_test)

    # Python is optional test tooling and is never used to run the application.
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME server_foundation COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/server_test.py" "$<TARGET_FILE:booktimer>")
        set_tests_properties(server_foundation PROPERTIES TIMEOUT 90)
        add_test(NAME authentication_api COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/auth_api_test.py" "$<TARGET_FILE:booktimer>")
        add_test(NAME catalog_api COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/catalog_api_test.py" "$<TARGET_FILE:booktimer>")
        add_test(NAME study_plan_api COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/study_plan_api_test.py" "$<TARGET_FILE:booktimer>")
        add_test(NAME order_api COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/order_api_test.py" "$<TARGET_FILE:booktimer>")
        add_test(NAME management_api COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/management_api_test.py" "$<TARGET_FILE:booktimer>")
        add_test(NAME cover_api COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/cover_api_test.py" "$<TARGET_FILE:booktimer>")
        set_tests_properties(cover_api PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
        set_tests_properties(authentication_security authentication_api catalog_api study_plan_api order_api management_api PROPERTIES TIMEOUT 90)
    else()
        message(STATUS "Python interpreter unavailable. Skipping the HTTP integration test.")
    endif()
endif()
