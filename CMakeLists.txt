cmake_minimum_required(VERSION 3.25)
project(b-music VERSION 0.1.0 LANGUAGES C CXX)
if (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    set(CMAKE_OBJCXX_EXTENSIONS OFF)
endif ()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif ()

if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    foreach (language C CXX)
        set(CMAKE_${language}_FLAGS_RELEASE "/O1 /Ob1 /Gy /Gw /GL /DNDEBUG")
        set(CMAKE_${language}_FLAGS_MINSIZEREL "/O1 /Ob1 /Gy /Gw /GL /DNDEBUG")
    endforeach ()
    foreach (kind EXE SHARED MODULE)
        set(CMAKE_${kind}_LINKER_FLAGS_RELEASE "/INCREMENTAL:NO /LTCG /OPT:REF /OPT:ICF")
        set(CMAKE_${kind}_LINKER_FLAGS_MINSIZEREL "/INCREMENTAL:NO /LTCG /OPT:REF /OPT:ICF")
    endforeach ()
    set(CMAKE_STATIC_LINKER_FLAGS_RELEASE "/LTCG")
    set(CMAKE_STATIC_LINKER_FLAGS_MINSIZEREL "/LTCG")
else ()
    if (APPLE)
        set(BMS_SIZE_FLAGS "-Os -ffunction-sections -fdata-sections -DNDEBUG")
        set(BMS_DEAD_STRIP "-Wl,-dead_strip -s")
    else ()
        set(BMS_SIZE_FLAGS "-Os -ffunction-sections -fdata-sections -flto -DNDEBUG")
        set(BMS_DEAD_STRIP "-flto -Wl,--gc-sections -s")
        if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_AR AND CMAKE_CXX_COMPILER_RANLIB)
            set(CMAKE_AR ${CMAKE_CXX_COMPILER_AR})
            set(CMAKE_RANLIB ${CMAKE_CXX_COMPILER_RANLIB})
            string(REPLACE "-flto" "-flto=auto" BMS_DEAD_STRIP ${BMS_DEAD_STRIP})
        endif ()
    endif ()
    foreach (language C CXX OBJC OBJCXX)
        set(CMAKE_${language}_FLAGS_RELEASE ${BMS_SIZE_FLAGS})
        set(CMAKE_${language}_FLAGS_MINSIZEREL ${BMS_SIZE_FLAGS})
    endforeach ()
    foreach (kind EXE SHARED MODULE)
        set(CMAKE_${kind}_LINKER_FLAGS_RELEASE ${BMS_DEAD_STRIP})
        set(CMAKE_${kind}_LINKER_FLAGS_MINSIZEREL ${BMS_DEAD_STRIP})
    endforeach ()
endif ()

include(cmake/dependencies.cmake)
include(cmake/embed.cmake)

file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp)
add_library(core STATIC ${CORE_SOURCES})
target_include_directories(core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(core PRIVATE ${BMS_ZLIB_INCLUDE_DIRS})
target_link_libraries(core PUBLIC ${BMS_CURL_TARGET} ZLIB::ZLIB nlohmann_json::nlohmann_json)
if (WIN32)
    target_compile_definitions(core PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    target_link_libraries(core PUBLIC bcrypt crypt32)
endif ()
if (MSVC)
    target_compile_options(core PRIVATE /W4 /utf-8 /permissive- /Zc:__cplusplus $<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
else ()
    target_compile_options(core PRIVATE -Wall -Wextra)
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/core/audio/fingerprint.cpp
                                ${CMAKE_CURRENT_SOURCE_DIR}/src/core/audio/automix.cpp
            PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif ()

if (MSVC)
    add_compile_options(/utf-8 /W3 /permissive- /Zc:__cplusplus $<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif ()

set(FREETYPE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype)
if (WIN32)
    set(FREETYPE_SYSTEM_SOURCES ${FREETYPE_DIR}/builds/windows/ftsystem.c ${FREETYPE_DIR}/builds/windows/ftdebug.c)
else ()
    set(FREETYPE_SYSTEM_SOURCES ${FREETYPE_DIR}/src/base/ftsystem.c ${FREETYPE_DIR}/src/base/ftdebug.c)
endif ()
add_library(freetype STATIC
        ${FREETYPE_DIR}/src/base/ftbase.c
        ${FREETYPE_DIR}/src/base/ftbbox.c
        ${FREETYPE_DIR}/src/base/ftbitmap.c
        ${FREETYPE_DIR}/src/base/ftinit.c
        ${FREETYPE_DIR}/src/base/ftmm.c
        ${FREETYPE_DIR}/src/base/ftsynth.c
        ${FREETYPE_SYSTEM_SOURCES}
        ${FREETYPE_DIR}/src/autofit/autofit.c
        ${FREETYPE_DIR}/src/cff/cff.c
        ${FREETYPE_DIR}/src/gzip/ftgzip.c
        ${FREETYPE_DIR}/src/psaux/psaux.c
        ${FREETYPE_DIR}/src/pshinter/pshinter.c
        ${FREETYPE_DIR}/src/psnames/psnames.c
        ${FREETYPE_DIR}/src/sfnt/sfnt.c
        ${FREETYPE_DIR}/src/smooth/smooth.c
        ${FREETYPE_DIR}/src/truetype/truetype.c)
target_include_directories(freetype PUBLIC ${FREETYPE_DIR}/include PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype-config)
target_compile_definitions(freetype PRIVATE FT2_BUILD_LIBRARY FT_CONFIG_OPTION_SUBPIXEL_RENDERING
        "FT_CONFIG_MODULES_H=<b-music-ftmodule.h>" _CRT_NONSTDC_NO_WARNINGS)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
if (WIN32)
    set(IMGUI_PLATFORM_SOURCES ${IMGUI_DIR}/backends/imgui_impl_win32.cpp)
else ()
    set(IMGUI_PLATFORM_SOURCES ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp)
endif ()
add_library(imgui STATIC
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/misc/freetype/imgui_freetype.cpp
        ${IMGUI_PLATFORM_SOURCES}
        ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS IMGUI_DISABLE_DEFAULT_FONT IMGUI_ENABLE_FREETYPE
        IMGUI_USE_WCHAR32)
target_link_libraries(imgui PUBLIC freetype)
if (NOT WIN32)
    target_link_libraries(imgui PUBLIC ${BMS_SDL3_TARGET})
endif ()

add_library(qrcodegen STATIC third_party/qrcodegen/qrcodegen.c)
target_include_directories(qrcodegen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/qrcodegen)

add_library(duktape STATIC third_party/duktape/duktape.c)
target_include_directories(duktape PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/duktape)
if (MSVC)
    target_compile_options(duktape PRIVATE /w)
else ()
    target_compile_options(duktape PRIVATE -w)
endif ()

add_library(sqlite3 STATIC third_party/sqlite3/sqlite3.c)
target_include_directories(sqlite3 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite3)
target_compile_definitions(sqlite3 PRIVATE
        SQLITE_OMIT_LOAD_EXTENSION
        SQLITE_DQS=0
        SQLITE_THREADSAFE=1
        SQLITE_DEFAULT_MEMSTATUS=0)
if (MSVC)
    target_compile_options(sqlite3 PRIVATE /w)
else ()
    target_compile_options(sqlite3 PRIVATE -w)
endif ()
if (UNIX AND NOT APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(sqlite3 PRIVATE Threads::Threads)
endif ()

file(GLOB_RECURSE UI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/*.cpp)
list(FILTER UI_SOURCES EXCLUDE REGEX "/src/ui/imgui/screens/")
find_program(PYTHON_ON_PATH NAMES python python3)
find_package(Python3 COMPONENTS Interpreter QUIET)
set(FONT_PYTHON "")
foreach (candidate IN ITEMS "${PYTHON_ON_PATH}" "${Python3_EXECUTABLE}")
    if (candidate AND NOT FONT_PYTHON)
        execute_process(COMMAND ${candidate} -c "import fontTools" RESULT_VARIABLE FONTTOOLS_MISSING OUTPUT_QUIET ERROR_QUIET)
        if (FONTTOOLS_MISSING EQUAL 0)
            set(FONT_PYTHON ${candidate})
        endif ()
    endif ()
endforeach ()
set(GENERATED_FONTS ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFonts.cpp)
if (FONT_PYTHON)
    set(GENERATED_FONTS_STAMP ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFonts.stamp)
    file(GLOB_RECURSE ICON_SOURCES CONFIGURE_DEPENDS
            ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.h
            ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/*.h)
    add_custom_command(OUTPUT ${GENERATED_FONTS_STAMP}
            BYPRODUCTS ${GENERATED_FONTS}
            COMMAND ${FONT_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.py ${GENERATED_FONTS} ${GENERATED_FONTS_STAMP}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.py ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/SSTRg.TTF
                    ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/lucide.ttf
                    ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/BarlowCondensed-Digits.ttf ${ICON_SOURCES}
            COMMENT "Cutting the built-in fonts down to what is used"
            VERBATIM)
    list(APPEND UI_SOURCES ${GENERATED_FONTS} ${GENERATED_FONTS_STAMP})
else ()
    message(STATUS "No Python with fontTools (pip install fonttools): the built-in fonts are compiled in whole")
    embed_files(OUTPUT ${GENERATED_FONTS} HEADER EmbeddedFonts.h NAMESPACE EmbeddedFonts FILES
            textFont assets/fonts/SSTRg.TTF
            iconFont assets/fonts/lucide.ttf
            digitFont assets/fonts/BarlowCondensed-Digits.ttf)
    list(APPEND UI_SOURCES ${GENERATED_FONTS})
endif ()
add_library(ui STATIC ${UI_SOURCES})
target_include_directories(ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/fonts)
target_include_directories(ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
target_link_libraries(ui PUBLIC imgui)
if (WIN32)
    target_link_libraries(ui PUBLIC ${BMS_CURL_TARGET} advapi32 winhttp opengl32 shell32 winmm windowsapp)
else ()
    target_link_libraries(ui PUBLIC ${BMS_SDL3_TARGET} ${BMS_CURL_TARGET})
    if (APPLE)
        target_link_libraries(ui PUBLIC "-framework CoreText" "-framework CoreFoundation")
    else ()
        target_link_libraries(ui PUBLIC ${CMAKE_DL_LIBS})
    endif ()
endif ()

file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp)
if (WIN32)
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/SystemColorsLinux\\.cpp$")
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/player/MediaControlsLinux\\.cpp$")
elseif (APPLE)
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/SystemColors(Windows|Linux)\\.cpp$")
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/player/MediaControls(Windows|Linux)\\.cpp$")
    list(APPEND APP_SOURCES src/app/system/SystemColorsMac.mm src/app/player/MediaControlsMac.mm)
else ()
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/system/SystemColorsWindows\\.cpp$")
    list(FILTER APP_SOURCES EXCLUDE REGEX "/src/app/player/MediaControlsWindows\\.cpp$")
endif ()
embed_files(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/ChineseTable.cpp HEADER app/music/ChineseTable.h NAMESPACE ChineseTable FILES
        data third_party/opencc/table.bin)
list(APPEND APP_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/generated/ChineseTable.cpp)
set(GENERATED_ANTHOLOGY ${CMAKE_CURRENT_BINARY_DIR}/generated/AnthologyData.cpp)
set(ANTHOLOGY_PYTHON "")
foreach (candidate IN ITEMS "${Python3_EXECUTABLE}" "${PYTHON_ON_PATH}")
    if (candidate AND NOT ANTHOLOGY_PYTHON)
        execute_process(COMMAND ${candidate} -c "import sys; raise SystemExit(0 if sys.version_info >= (3, 6) else 1)"
                RESULT_VARIABLE ANTHOLOGY_PYTHON_MISSING OUTPUT_QUIET ERROR_QUIET)
        if (ANTHOLOGY_PYTHON_MISSING EQUAL 0)
            set(ANTHOLOGY_PYTHON ${candidate})
        endif ()
    endif ()
endforeach ()
if (ANTHOLOGY_PYTHON)
    set(GENERATED_ANTHOLOGY_STAMP ${CMAKE_CURRENT_BINARY_DIR}/generated/AnthologyData.stamp)
    add_custom_command(OUTPUT ${GENERATED_ANTHOLOGY_STAMP}
            BYPRODUCTS ${GENERATED_ANTHOLOGY}
            COMMAND ${ANTHOLOGY_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_bin.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/assets/anthology/poems.zlib
                    ${GENERATED_ANTHOLOGY}
                    app/music/AnthologyData.h
                    AnthologyData
                    builtin
                    ${GENERATED_ANTHOLOGY_STAMP}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_bin.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/assets/anthology/poems.zlib
            COMMENT "Embedding anthology data"
            VERBATIM)
    list(APPEND APP_SOURCES ${GENERATED_ANTHOLOGY} ${GENERATED_ANTHOLOGY_STAMP})
else ()
    embed_files(OUTPUT ${GENERATED_ANTHOLOGY} HEADER app/music/AnthologyData.h NAMESPACE AnthologyData FILES
            builtin assets/anthology/poems.zlib)
    list(APPEND APP_SOURCES ${GENERATED_ANTHOLOGY})
endif ()
add_library(app STATIC ${APP_SOURCES})
target_include_directories(app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
                                       ${CMAKE_CURRENT_SOURCE_DIR}/third_party/amll-parser
                                       ${BMS_ZLIB_INCLUDE_DIRS})
target_compile_definitions(app PUBLIC B_MUSIC_VERSION="${PROJECT_VERSION}")
set(BMS_GIT_COMMIT "" CACHE STRING "Short git hash shown on the about page when the source has no .git")
find_package(Git QUIET)
add_custom_target(git_commit
        COMMAND ${CMAKE_COMMAND} -DGIT=${GIT_EXECUTABLE} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                -DCOMMIT=${BMS_GIT_COMMIT} -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/GitCommit.h
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/git_commit.cmake
        BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/GitCommit.h
        VERBATIM)
add_dependencies(app git_commit)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(app PUBLIC core nlohmann_json::nlohmann_json ZLIB::ZLIB)
target_link_libraries(app PUBLIC ffmpeg miniaudio PRIVATE ${BMS_CURL_TARGET} sqlite3)
if (WIN32)
    target_compile_definitions(app PRIVATE NOMINMAX)
endif ()
if (WIN32)
    target_link_libraries(app PUBLIC shell32 shcore shlwapi ole32 advapi32 crypt32 mfplat mfreadwrite mfuuid uuid windowsapp)
elseif (APPLE)
    target_link_libraries(app PUBLIC "-framework Foundation" "-framework AppKit" "-framework MediaPlayer")
else ()
    target_link_libraries(app PUBLIC ${BMS_SDL3_TARGET} ${CMAKE_DL_LIBS})
endif ()

embed_files(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedSounds.cpp HEADER ui/imgui/screens/shell/EmbeddedSounds.h NAMESPACE EmbeddedSounds FILES
        press assets/sounds/press.wav
        tick assets/sounds/tick.wav
        release assets/sounds/release.wav
        page assets/sounds/page.wav
        pulse assets/sounds/pulse.wav)
embed_files(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedImages.cpp HEADER ui/imgui/screens/shell/EmbeddedImages.h NAMESPACE EmbeddedImages FILES
        logoSvg assets/images/logo.svg
        calendarBg assets/images/calendar_bg.png)
embed_tree(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedThemes.cpp HEADER ui/imgui/screens/theme/EmbeddedThemes.h
        NAMESPACE EmbeddedThemes ROOT assets/themes)

file(GLOB_RECURSE SHELL_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/screens/*.cpp)
if (WIN32)
    list(FILTER SHELL_SOURCES EXCLUDE REGEX "/src/ui/imgui/screens/shell/(SdlWindow|ImGuiAppSdl)\\.cpp$")
    set(APP_RESOURCES src/app.rc)
    set_source_files_properties(src/app.rc PROPERTIES COMPILE_DEFINITIONS
            "B_MUSIC_FILE_VERSION=${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0;B_MUSIC_RC_VERSION=${PROJECT_VERSION}")
else ()
    list(FILTER SHELL_SOURCES EXCLUDE REGEX "/src/ui/imgui/screens/shell/(BorderlessWindow|ResizeSurface|WindowShadow|ImGuiApp)\\.cpp$")
    if (APPLE)
        list(APPEND SHELL_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/imgui/screens/shell/SdlWindowMac.mm)
    else ()
        find_path(BMS_X11_INCLUDE X11/Xlib.h)
        if (BMS_X11_INCLUDE)
            set_source_files_properties(src/ui/imgui/screens/shell/SdlWindow.cpp PROPERTIES
                    COMPILE_OPTIONS "-idirafter;${BMS_X11_INCLUDE}")
        endif ()
    endif ()
    set(APP_RESOURCES "")
endif ()
add_executable(b-music WIN32 src/main.cpp ${SHELL_SOURCES} ${APP_RESOURCES}
        ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedSounds.cpp ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedThemes.cpp
        ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedImages.cpp)
target_include_directories(b-music PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR}/generated
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nanosvg)
target_link_libraries(b-music PRIVATE app ui imgui duktape qrcodegen)
if (WIN32)
    target_link_libraries(b-music PRIVATE opengl32 dwmapi imm32 shell32 ole32 windowscodecs)
endif ()
if (MSVC)
    set_target_properties(b-music PROPERTIES LINK_FLAGS "/ENTRY:mainCRTStartup")
endif ()

option(BMS_UPX "Compress MinSizeRel builds with UPX" ON)
if (BMS_UPX AND NOT APPLE)
    find_program(BMS_UPX_EXECUTABLE NAMES upx)
    if (BMS_UPX_EXECUTABLE)
        add_custom_command(TARGET b-music POST_BUILD
                COMMAND ${CMAKE_COMMAND} -DUPX=${BMS_UPX_EXECUTABLE} -DFILE=$<TARGET_FILE:b-music> -DCONFIG=$<CONFIG>
                        -DDEST=${CMAKE_CURRENT_SOURCE_DIR}/builds -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/upx.cmake
                VERBATIM)
    else ()
        message(STATUS "UPX not found: MinSizeRel builds stay uncompressed")
    endif ()
endif ()
