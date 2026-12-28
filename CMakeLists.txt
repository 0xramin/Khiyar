cmake_minimum_required(VERSION 3.14)

project(Khiyar
    VERSION 0.1.0
    DESCRIPTION "Cross-platform smart Persian/English typing assistant in C99 + CUI"
    LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(WIN32)
    add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00)
endif()
if(MSVC)
    add_compile_options(/utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

include(GNUInstallDirs)

option(KHIYAR_BUILD_UI "Build the CUI desktop application" ON)
option(KHIYAR_BUILD_CLI "Build the terminal CLI tool" ON)
option(KHIYAR_BUILD_TESTS "Build C99 core unit tests" ON)
set(KHIYAR_LINUX_BACKEND "ibus" CACHE STRING "Linux input backend: ibus (default) or evdev (experimental)")
set_property(CACHE KHIYAR_LINUX_BACKEND PROPERTY STRINGS ibus evdev)

# --- Portable C99 Core Library ---
add_library(khiyar_core STATIC
    src/core/utf8.c
    src/core/keymap.c
    src/core/dict.c
    src/core/persian.c
    src/core/engine.c
    src/core/config.c
    src/core/diagnostics.c)

target_include_directories(khiyar_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
    target_compile_options(khiyar_core PRIVATE /W4 /utf-8)
    target_compile_definitions(khiyar_core PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(khiyar_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- Platform Backend Library ---
if(WIN32)
    add_library(khiyar_platform STATIC
        src/platform/win32/platform_win32.c
        src/platform/font_manager.c
        src/platform/updater.c)
    target_link_libraries(khiyar_platform PUBLIC khiyar_core user32 shell32 advapi32 ole32 oleaut32 gdi32 winhttp)
elseif(APPLE)
    enable_language(OBJC)
    set_source_files_properties(src/platform/macos/tray_macos.m
        PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    add_library(khiyar_platform STATIC
        src/platform/macos/platform_macos.c
        src/platform/macos/tray_macos.m
        src/platform/font_manager.c
        src/platform/updater.c)
    target_link_libraries(khiyar_platform PUBLIC khiyar_core "-framework Cocoa" "-framework QuartzCore" "-framework ApplicationServices" "-framework Carbon" pthread)
else()
    if(KHIYAR_LINUX_BACKEND STREQUAL "evdev")
        add_library(khiyar_platform STATIC
            src/platform/linux/platform_linux_evdev.c
            src/platform/font_manager.c
            src/platform/updater.c)
        target_compile_definitions(khiyar_platform PUBLIC KHIYAR_LINUX_EVDEV)
        target_link_libraries(khiyar_platform PUBLIC khiyar_core pthread ${CMAKE_DL_LIBS})
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(GIO QUIET gio-2.0)
            if(GIO_FOUND)
                target_compile_definitions(khiyar_platform PRIVATE KHIYAR_HAVE_GIO)
                target_include_directories(khiyar_platform PRIVATE ${GIO_INCLUDE_DIRS})
                target_link_libraries(khiyar_platform PUBLIC ${GIO_LIBRARIES})
            endif()
        endif()
    else()
        add_library(khiyar_platform STATIC
            src/platform/linux/platform_linux_ibus.c
            src/platform/font_manager.c
            src/platform/updater.c)
        target_link_libraries(khiyar_platform PUBLIC khiyar_core pthread ${CMAKE_DL_LIBS})
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(IBUS QUIET ibus-1.0)
            if(IBUS_FOUND)
                target_compile_definitions(khiyar_platform PRIVATE KHIYAR_HAVE_IBUS)
                target_include_directories(khiyar_platform PRIVATE ${IBUS_INCLUDE_DIRS})
                target_link_libraries(khiyar_platform PUBLIC ${IBUS_LIBRARIES})
            endif()
            pkg_check_modules(GIO QUIET gio-2.0)
            if(GIO_FOUND)
                target_compile_definitions(khiyar_platform PRIVATE KHIYAR_HAVE_GIO)
                target_include_directories(khiyar_platform PRIVATE ${GIO_INCLUDE_DIRS})
                target_link_libraries(khiyar_platform PUBLIC ${GIO_LIBRARIES})
            endif()
        endif()
        configure_file(
            ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/linux/khiyar.ibus.xml.in
            ${CMAKE_CURRENT_BINARY_DIR}/khiyar.ibus.xml
            @ONLY)
    endif()
endif()

if(MSVC)
    target_compile_options(khiyar_platform PRIVATE /W3 /utf-8)
    target_compile_definitions(khiyar_platform PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(khiyar_platform PRIVATE -Wall -Wextra)
endif()

# --- CLI Tool ---
if(KHIYAR_BUILD_CLI)
    add_executable(khiyar_cli src/cli/khiyar_cli.c)
    target_link_libraries(khiyar_cli PRIVATE khiyar_core khiyar_platform)
endif()

# --- Unit Tests ---
if(KHIYAR_BUILD_TESTS)
    enable_testing()
    add_executable(test_core tests/test_core.c)
    target_link_libraries(test_core PRIVATE khiyar_core khiyar_platform)
    add_test(NAME khiyar_core_tests COMMAND test_core)
endif()

# --- Desktop UI powered by CUI (with Persian OpenType shaping ON) ---
if(KHIYAR_BUILD_UI)
    set(CUI_TEXT_SHAPING ON CACHE BOOL "Enable Persian/Arabic OpenType shaping & BiDi in CUI" FORCE)
    set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/CUI)

    set(KH_UI_SOURCES
        src/ui/ui_main.c
        src/ui/ui_font.c
        src/ui/ui_dashboard.c
        src/ui/ui_settings.c
        src/ui/ui_dictionary.c
        src/ui/ui_fonts_system.c
        src/ui/ui_tray_menu.c)
    if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/khiyar.rc")
        list(APPEND KH_UI_SOURCES assets/icons/khiyar.rc)
    endif()
    add_executable(khiyar ${KH_UI_SOURCES})
    if(WIN32)
        set_target_properties(khiyar PROPERTIES OUTPUT_NAME "Khiyar")
    endif()

    target_link_libraries(khiyar PRIVATE khiyar_core khiyar_platform cui::cui)
    cui_app_target(khiyar)
    if(MINGW)
        find_program(KH_MAKE_PROG make)
        if(NOT KH_MAKE_PROG)
            target_link_options(khiyar PRIVATE $<$<CONFIG:Release,MinSizeRel>:-fno-lto>)
        endif()
    endif()

    if(MSVC)
        target_compile_options(khiyar PRIVATE /W3 /utf-8)
        target_compile_definitions(khiyar PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(khiyar PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
    endif()

    # Copy assets alongside binaries for out-of-the-box execution
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets")
        add_custom_command(TARGET khiyar POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets"
                "$<TARGET_FILE_DIR:khiyar>/assets")
    endif()
endif()

# --- Install Rules (supports Linux IBus component registration & system packaging) ---
if(KHIYAR_BUILD_UI)
    install(TARGETS khiyar RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(KHIYAR_BUILD_CLI)
    install(TARGETS khiyar_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/khiyar/assets")
endif()
if(UNIX AND NOT APPLE)
    if(NOT KHIYAR_LINUX_BACKEND STREQUAL "evdev")
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/khiyar.ibus.xml"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/ibus/component")
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/khiyar.png")
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/khiyar.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
            RENAME "khiyar.png")
    endif()
endif()
