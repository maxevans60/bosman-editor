cmake_minimum_required(VERSION 3.16)
project(bosman_editor VERSION 0.1.0 LANGUAGES C)

# Bosman Editor: a C core that reads saves and databases through the game's schema.json, a command line with no
# screens (bosman-editor-cli), and a window app on SDL2 and Dear ImGui (bosman-editor). Only the screen layer is C++.

option(BOSMAN_UI "Build the window app bosman-editor (needs SDL2 and a C++ compiler)" ON)
set(BOSMAN_TEST_SAVE "" CACHE FILEPATH "A save for the test sample_save (tests/expected/cp-2008-game-sample.tsv)")
set(BOSMAN_TEST_DATA "" CACHE PATH "A Data folder for the test sample_database (tests/expected/game-data-loader-sample.tsv)")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(bosman_core STATIC
    src/core/cli.c
    src/core/container.c
    src/core/dataset.c
    src/core/dump.c
    src/core/files.c
    src/core/json.c
    src/core/schema.c
    src/core/scoutlist.c
    src/core/sections.c
    src/core/saved.c
    src/core/search.c
    src/core/text.c)
target_include_directories(bosman_core PUBLIC src/core)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bosman_core PRIVATE -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion)
endif()
if(NOT WIN32)
    target_link_libraries(bosman_core PUBLIC m)
endif()

add_executable(bosman-editor-cli src/cli/main.c)
target_link_libraries(bosman-editor-cli PRIVATE bosman_core)

if(MINGW)
    # One file to ship (with SDL2.dll for the window app): no libgcc or libstdc++ DLLs.
    target_link_options(bosman-editor-cli PRIVATE -static-libgcc -static)
endif()

if(BOSMAN_UI)
    enable_language(CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    find_package(SDL2 REQUIRED CONFIG)
    set(IMGUI third_party/imgui)
    add_library(imgui STATIC
        ${IMGUI}/imgui.cpp
        ${IMGUI}/imgui_draw.cpp
        ${IMGUI}/imgui_tables.cpp
        ${IMGUI}/imgui_widgets.cpp
        ${IMGUI}/backends/imgui_impl_sdl2.cpp
        ${IMGUI}/backends/imgui_impl_sdlrenderer2.cpp)
    target_include_directories(imgui PUBLIC ${IMGUI} ${IMGUI}/backends)
    if(TARGET SDL2::SDL2)
        target_link_libraries(imgui PUBLIC SDL2::SDL2)
    else()
        target_link_libraries(imgui PUBLIC SDL2::SDL2-static)
    endif()

    # The fonts and icons of look A, built into the program: Inter, JetBrains Mono (OFL) and Lucide (ISC).
    set(FONT_NAMES font_inter_regular font_inter_medium font_inter_semibold font_mono font_lucide)
    set(FONT_FILES ${CMAKE_SOURCE_DIR}/third_party/inter/Inter-Regular.ttf
        ${CMAKE_SOURCE_DIR}/third_party/inter/Inter-Medium.ttf
        ${CMAKE_SOURCE_DIR}/third_party/inter/Inter-SemiBold.ttf
        ${CMAKE_SOURCE_DIR}/third_party/jetbrains-mono/JetBrainsMono-Regular.ttf
        ${CMAKE_SOURCE_DIR}/third_party/lucide/lucide.ttf)
    set(FONTS_C ${CMAKE_BINARY_DIR}/fonts.c)
    string(REPLACE ";" "|" FONT_NAMES_ARG "${FONT_NAMES}")
    string(REPLACE ";" "|" FONT_FILES_ARG "${FONT_FILES}")
    add_custom_command(OUTPUT ${FONTS_C}
        COMMAND ${CMAKE_COMMAND} "-DOUT=${FONTS_C}" "-DNAMES=${FONT_NAMES_ARG}" "-DFILES=${FONT_FILES_ARG}"
                -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
        VERBATIM
        DEPENDS ${FONT_FILES} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
        COMMENT "Building the fonts into the program")
    add_executable(bosman-editor WIN32 src/ui/main.cpp src/ui/scout.cpp src/ui/scout_draw.cpp src/ui/file_dialog.cpp
                   src/ui/tour.cpp src/ui/theme.cpp src/ui/labels.cpp src/ui/platform.cpp ${FONTS_C})
    target_link_libraries(bosman-editor PRIVATE bosman_core imgui)
    if(APPLE)
        target_link_libraries(bosman-editor PRIVATE objc) # the title bar (src/ui/platform.cpp)
    endif()
    # The labels of the window, tested on their own (no window).
    add_executable(labels_test tests/labels_test.cpp src/ui/labels.cpp)
    target_include_directories(labels_test PRIVATE src/ui)
    if(MINGW)
        target_link_options(labels_test PRIVATE -static-libgcc -static-libstdc++ -static)
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(bosman-editor PRIVATE -Wall -Wextra -Wshadow)
    endif()
    if(TARGET SDL2::SDL2main)
        target_link_libraries(bosman-editor PRIVATE SDL2::SDL2main)
    endif()
    if(MINGW)
        target_link_options(bosman-editor PRIVATE -static-libgcc -static-libstdc++ -static)
    endif()
    # The program finds SDL2 beside itself. A build also looks in the folder of the SDL2 it was built with, so
    # that the tests run before packaging; tools/linux/in_container.sh sets LD_LIBRARY_PATH instead.
    set(SDL2_TARGET SDL2::SDL2)
    if(NOT TARGET SDL2::SDL2)
        set(SDL2_TARGET SDL2::SDL2-static)
    endif()
    get_target_property(SDL2_LIB ${SDL2_TARGET} IMPORTED_LOCATION_RELEASE)
    if(NOT SDL2_LIB)
        get_target_property(SDL2_LIB ${SDL2_TARGET} IMPORTED_LOCATION)
    endif()
    if(SDL2_LIB)
        get_filename_component(SDL2_LIB_DIR "${SDL2_LIB}" DIRECTORY)
    endif()
    if(APPLE)
        set_target_properties(bosman-editor PROPERTIES BUILD_RPATH "@executable_path;${SDL2_LIB_DIR}"
                              INSTALL_RPATH "@executable_path")
    elseif(UNIX)
        set_target_properties(bosman-editor PROPERTIES SKIP_BUILD_RPATH ON BUILD_WITH_INSTALL_RPATH ON
                              INSTALL_RPATH "\$ORIGIN")
    endif()
endif()

enable_testing()
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND NOT CMAKE_CROSSCOMPILING)
    set(SCHEMA ${CMAKE_SOURCE_DIR}/tests/data/schema-v1.json)
    add_test(NAME cli COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/cli_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA})
    # The game's own values for cp-2008.sav (a 2008 checkpoint save of game 0.8.3) and for the Data folder of the
    # game (3.9.68 data), made by tools/make_game_sample.py. Each test skips when its file is not given.
    add_test(NAME sample_save COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/sample_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA} --save "${BOSMAN_TEST_SAVE}"
             ${CMAKE_SOURCE_DIR}/tests/expected/cp-2008-game-sample.tsv 2d7b84fe76e4f27659507341925efcd6)
    add_test(NAME sample_database COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/sample_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA} --database "${BOSMAN_TEST_DATA}"
             ${CMAKE_SOURCE_DIR}/tests/expected/game-data-loader-sample.tsv 8792824b6ca5ec1b4f79bd7ab35041fa)
    # Scout search (slice 5): each search, CSV file and comparison on cp-2008.sav against the results that
    # tools/make_search_expected.py finds in the game's own values.
    add_test(NAME search_save COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/search_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA} "${BOSMAN_TEST_SAVE}"
             ${CMAKE_SOURCE_DIR}/tests/expected/search-cp-2008.json 2d7b84fe76e4f27659507341925efcd6)
    # Contracts, sectioned save parts and scout lists (slice 7), with the made-up save of cli_test.py.
    add_test(NAME contracts COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/contracts_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA})
    # Saved searches (slice 6): keep, list, run again, replace and delete, with the made-up save of cli_test.py.
    add_test(NAME saved COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/saved_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA})
    set_tests_properties(sample_save sample_database search_save PROPERTIES SKIP_RETURN_CODE 77)
endif()
if(BOSMAN_UI AND NOT CMAKE_CROSSCOMPILING)
    # The window opens, draws 30 frames and closes (no screen needed).
    add_test(NAME ui_opens COMMAND bosman-editor)
    set_tests_properties(ui_opens PROPERTIES ENVIRONMENT "BOSMAN_UI_FRAMES=30;SDL_VIDEODRIVER=dummy")
    # With options, the window app runs the command line.
    add_test(NAME labels COMMAND labels_test)
    add_test(NAME ui_runs_cli COMMAND bosman-editor --version)
    set_tests_properties(ui_runs_cli PROPERTIES PASS_REGULAR_EXPRESSION "^Bosman Editor ")
endif()
