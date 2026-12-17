cmake_minimum_required(VERSION 3.16)
project(bosman_editor VERSION 0.3.0 LANGUAGES C)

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

# The zstd decoder (BSD, third_party/zstd): the app reads the game's schema.json out of the game's Linux AppImage,
# whose squashfs part is zstd (src/core/squash.c). Decoding only, in plain C.
set(ZSTD third_party/zstd)
add_library(zstd_decode STATIC
    ${ZSTD}/common/debug.c
    ${ZSTD}/common/entropy_common.c
    ${ZSTD}/common/error_private.c
    ${ZSTD}/common/fse_decompress.c
    ${ZSTD}/common/xxhash.c
    ${ZSTD}/common/zstd_common.c
    ${ZSTD}/decompress/huf_decompress.c
    ${ZSTD}/decompress/zstd_ddict.c
    ${ZSTD}/decompress/zstd_decompress.c
    ${ZSTD}/decompress/zstd_decompress_block.c)
target_include_directories(zstd_decode PUBLIC ${ZSTD})
target_compile_definitions(zstd_decode PRIVATE ZSTD_DISABLE_ASM=1 ZSTD_MULTITHREAD=0 ZSTD_LEGACY_SUPPORT=0)

# The schema.json of the game release in BOSMAN_BUILTIN_GAME_RELEASE (src/core/version.h), byte for byte: the app
# uses it when it cannot find the game.
set(BUILTIN_SCHEMA ${CMAKE_SOURCE_DIR}/src/core/builtin/schema-0.8.4.json)
set(BUILTIN_C ${CMAKE_BINARY_DIR}/builtin_schema.c)
add_custom_command(OUTPUT ${BUILTIN_C}
    COMMAND ${CMAKE_COMMAND} "-DOUT=${BUILTIN_C}" "-DNAMES=builtin_schema" "-DFILES=${BUILTIN_SCHEMA}"
            -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    VERBATIM
    DEPENDS ${BUILTIN_SCHEMA} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Building the 0.8.4 schema into the program")

add_library(bosman_core STATIC
    ${BUILTIN_C}
    src/core/gamefind.c
    src/core/squash.c
    src/core/cli.c
    src/core/container.c
    src/core/dataset.c
    src/core/dbcheck.c
    src/core/delete.c
    src/core/sha256.c
    src/core/dump.c
    src/core/edit.c
    src/core/files.c
    src/core/json.c
    src/core/names.c
    src/core/create.c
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
target_link_libraries(bosman_core PRIVATE zstd_decode)
if(NOT WIN32)
    target_link_libraries(bosman_core PUBLIC m)
else()
    target_link_libraries(bosman_core PUBLIC advapi32) # the game's install folder in the registry (gamefind.c)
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

    # The fonts and icons of the look (look 2, Club colour), built into the program: Barlow and Barlow Semi
    # Condensed, Inter for the signs Barlow lacks and the window icon, JetBrains Mono (all OFL) and Lucide (ISC).
    set(FONT_NAMES font_barlow_regular font_barlow_medium font_barlow_semibold font_barlow_sc_semibold
        font_barlow_sc_bold font_inter_regular font_inter_semibold font_mono font_lucide)
    set(FONT_FILES ${CMAKE_SOURCE_DIR}/third_party/barlow/Barlow-Regular.ttf
        ${CMAKE_SOURCE_DIR}/third_party/barlow/Barlow-Medium.ttf
        ${CMAKE_SOURCE_DIR}/third_party/barlow/Barlow-SemiBold.ttf
        ${CMAKE_SOURCE_DIR}/third_party/barlow/BarlowSemiCondensed-SemiBold.ttf
        ${CMAKE_SOURCE_DIR}/third_party/barlow/BarlowSemiCondensed-Bold.ttf
        ${CMAKE_SOURCE_DIR}/third_party/inter/Inter-Regular.ttf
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
    add_executable(bosman-editor WIN32 src/ui/main.cpp src/ui/scout.cpp src/ui/scout_draw.cpp src/ui/edit_draw.cpp src/ui/db_screens.cpp src/ui/file_dialog.cpp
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
    # How the app finds the game's schema: the Mac app, the Windows install folder, the AppImage, the built-in schema.
    add_test(NAME game COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/game_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA})
    # Saved searches (slice 6): keep, list, run again, replace and delete, with the made-up save of cli_test.py.
    add_test(NAME saved COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/saved_test.py
             $<TARGET_FILE:bosman-editor-cli> ${SCHEMA})
    # Edit mode (slice 9): --set on made-up saves with the schema mark of game 0.8.4, read back with the test's own
    # reader of the container; the schema of 0.8.3 (no edited part) is refused.
    add_test(NAME edit COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/edit_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json ${SCHEMA})
    # The player move (slice 10): --move on a made-up save with a case for each rule, read back with the test's own
    # reader of the container.
    add_test(NAME move COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/move_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
    # The database editor (slice 11): --set on a made-up database, written to a new folder, read back with the test's
    # own reader of index.dat.
    add_test(NAME database_edit COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/database_edit_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
    # What the window's Edit screens take from the core (slice 12): --edit-fields and --check, on the made-up save
    # of move_test.py and the made-up database of database_edit_test.py.
    add_test(NAME edit_form COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/edit_form_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
    # The whole database check and fix (full editor slice 2, Q677): --check-database and --fix-database on made-up
    # databases with planted faults, and on the in-memory staff form of the Update Team databases.
    add_test(NAME database_check COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/database_check_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
    # Person names (full editor slice 5): first, second and common names on a made-up database with name runs by
    # nation, the name rows reused or added in the nation's run, and every link and id that moves with them.
    add_test(NAME names COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/names_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
    # Create needs a game schema with needed_names (game 0.8.10): the G8 schema.
    add_test(NAME create COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/create_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-v1-g8.json)
    # Every text a user sees has no game address and no source file line (Max, slice 7).
    add_test(NAME refusal_text COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/refusal_text_test.py
             ${CMAKE_SOURCE_DIR}/src/core ${CMAKE_SOURCE_DIR}/src/ui)
    # The delete of people and clubs (full editor slice 3, Q671): --delete on a made-up database, against the test's
    # own model of the delete, through the schema with named records (game main after G1) and the 0.8.4 one.
    add_test(NAME delete COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/delete_test.py
             $<TARGET_FILE:bosman-editor-cli> ${CMAKE_SOURCE_DIR}/tests/data/schema-v1-g8.json
             ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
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
    # The Edit screens (slice 12): the window runs an edit script with the code of its clicks and typing, and its
    # new save and database equal those of --set and --move byte for byte.
    if(Python3_FOUND)
        add_test(NAME ui_edit COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/ui_edit_test.py
                 $<TARGET_FILE:bosman-editor> $<TARGET_FILE:bosman-editor-cli>
                 ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json)
        # The screens of the full editor's slice 7: the database check, create, delete and person names give the
        # report, the notes and the folders of --check-database, --fix-database, --create, --delete and --set.
        add_test(NAME ui_screens COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tests/ui_screens_test.py
                 $<TARGET_FILE:bosman-editor> $<TARGET_FILE:bosman-editor-cli>
                 ${CMAKE_SOURCE_DIR}/tests/data/schema-0.8.4.json ${CMAKE_SOURCE_DIR}/tests/data/schema-v1-g8.json)
    endif()
endif()
