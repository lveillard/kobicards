cmake_minimum_required(VERSION 3.20)
project(kobicards VERSION 0.1.0 LANGUAGES C)

option(KC_BUILD_SIMULATOR "Build the interactive SDL3 simulator" OFF)
option(KC_BUILD_KOBO "Build the Kobo Libra Colour executable" OFF)

set(KC_APP_SUPPORT_SOURCES
    app/src/kc_keyboard.c
    app/src/kc_icons.c
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

add_library(kc_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(kc_sqlite PUBLIC third_party/sqlite)
target_compile_definitions(kc_sqlite PRIVATE
    SQLITE_DQS=0
    SQLITE_THREADSAFE=0
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_OMIT_SHARED_CACHE
    SQLITE_DEFAULT_FOREIGN_KEYS=1
    SQLITE_DEFAULT_MEMSTATUS=0
)

add_library(kc_core STATIC
    core/src/kc_db.c
    core/src/kc_ink.c
    core/src/kc_scene.c
    core/src/kc_scheduler.c
)
target_include_directories(kc_core PUBLIC core/include)
target_link_libraries(kc_core PUBLIC kc_sqlite)
if(UNIX)
    target_link_libraries(kc_core PUBLIC m)
endif()
if(NOT MSVC)
    target_compile_options(kc_core PRIVATE -Wall -Wextra -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(kc_db_test core/tests/kc_db_test.c)
    target_link_libraries(kc_db_test PRIVATE kc_core)
    add_test(NAME kc_db_test COMMAND kc_db_test)

    add_executable(kc_ink_test core/tests/kc_ink_test.c)
    target_link_libraries(kc_ink_test PRIVATE kc_core)
    add_test(NAME kc_ink_test COMMAND kc_ink_test)

    add_executable(kc_keyboard_test
        ${KC_APP_SUPPORT_SOURCES}
        app/tests/kc_keyboard_test.c
    )
    target_include_directories(kc_keyboard_test PRIVATE app/include)
    add_test(NAME kc_keyboard_test COMMAND kc_keyboard_test)

    add_executable(kc_panel_test
        simulator/src/kc_panel.c
        simulator/tests/kc_panel_test.c
    )
    target_include_directories(kc_panel_test PRIVATE app/include simulator/include)
    add_test(NAME kc_panel_test COMMAND kc_panel_test)

    add_executable(kc_app_test
        app/src/kc_app.c
        ${KC_APP_SUPPORT_SOURCES}
        app/tests/kc_app_test.c
    )
    target_include_directories(kc_app_test PRIVATE app/include)
    target_link_libraries(kc_app_test PRIVATE kc_core)
    add_test(NAME kc_app_test COMMAND kc_app_test)

    add_executable(kc_ui_test
        app/src/kc_app.c
        ${KC_APP_SUPPORT_SOURCES}
        app/src/kc_ui.c
        simulator/src/kc_panel.c
        simulator/tests/kc_ui_test.c
    )
    target_include_directories(kc_ui_test PRIVATE app/include simulator/include third_party/stb)
    target_link_libraries(kc_ui_test PRIVATE kc_core)
    add_test(NAME kc_ui_test COMMAND kc_ui_test
        ${CMAKE_SOURCE_DIR}/app/assets/fonts/NotoSans-Regular.ttf
        ${CMAKE_SOURCE_DIR}/app/assets/fonts/NotoSansCJKjp-Regular.otf)
endif()

add_executable(kc_seed tools/seed.c)
target_link_libraries(kc_seed PRIVATE kc_core)

if(BUILD_TESTING)
    add_executable(kc_seed_test tools/seed_test.c)
    target_link_libraries(kc_seed_test PRIVATE kc_sqlite)
    set(KC_TEST_SEED_DB "${CMAKE_BINARY_DIR}/kobicards-test-seed.sqlite")
    add_test(NAME kc_seed_build COMMAND kc_seed
        ${KC_TEST_SEED_DB}
        ${CMAKE_SOURCE_DIR}/app/assets/data/japanese_starter.tsv
        ${CMAKE_SOURCE_DIR}/app/assets/data/biology_cell_demo.tsv)
    set_tests_properties(kc_seed_build PROPERTIES FIXTURES_SETUP seeded_database)
    add_test(NAME kc_seed_test COMMAND kc_seed_test ${KC_TEST_SEED_DB})
    set_tests_properties(kc_seed_test PROPERTIES FIXTURES_REQUIRED seeded_database)
endif()

add_executable(kc_render_preview
    app/src/kc_app.c
    ${KC_APP_SUPPORT_SOURCES}
    app/src/kc_ui.c
    tools/render_preview.c
)
target_include_directories(kc_render_preview PRIVATE app/include third_party/stb)
target_link_libraries(kc_render_preview PRIVATE kc_core)

if(KC_BUILD_SIMULATOR)
    include(FetchContent)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.10/SDL3-3.4.10.tar.gz
        URL_HASH SHA256=12b34280415ec8418c864408b93d008a20a6530687ee613d60bfbd20411f2785
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(SDL3)
    add_executable(kobicards-simulator
        app/src/kc_app.c
        ${KC_APP_SUPPORT_SOURCES}
        app/src/kc_ui.c
        simulator/src/kc_panel.c
        simulator/src/main.c
    )
    target_include_directories(kobicards-simulator PRIVATE
        app/include simulator/include third_party/stb)
    target_link_libraries(kobicards-simulator PRIVATE kc_core SDL3::SDL3)
endif()

if(KC_BUILD_KOBO)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "KC_BUILD_KOBO requires a Linux Kobo cross-toolchain")
    endif()
    add_executable(kobicards
        app/src/kc_app.c
        ${KC_APP_SUPPORT_SOURCES}
        app/src/kc_ui.c
        app/platform/kobo/kobo_main.c
    )
    target_include_directories(kobicards PRIVATE app/include third_party/stb)
    target_link_libraries(kobicards PRIVATE kc_core)
    target_compile_options(kobicards PRIVATE -Wall -Wextra -Werror -Wno-unused-function)
    target_link_options(kobicards PRIVATE -static -Wl,--gc-sections)
endif()
