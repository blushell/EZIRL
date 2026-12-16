cmake_minimum_required(VERSION 3.16...3.28)

# Must be set before project() to affect the compiler checks.
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING
        "Minimum macOS version (matches OBS Studio 31+)" FORCE)
endif()

project(ezirl VERSION 1.0.1 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

if(DEFINED PLUGIN_VERSION_OVERRIDE)
    set(_PLUGIN_VER "${PLUGIN_VERSION_OVERRIDE}")
else()
    set(_PLUGIN_VER "${PROJECT_VERSION}")
endif()

# --- Plugin sources ---
add_library(ezirl MODULE
    src/plugin-main.c
    src/irl-source.c
    src/ingest-thread.c
    src/media-decoder.c
    src/event-handler.c
    src/webhook.c
    src/srtla-server.c
    src/obfuscation.cpp
    src/help-dialog.cpp
    src/stats-dialog.cpp
)

# OBS's Plugin Manager reads name and version from manifest.json in the
# plugin's data folder; generated so PROJECT_VERSION stays the one source
set(EZIRL_MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/data/manifest.json")
configure_file(cmake/manifest.json.in "${EZIRL_MANIFEST}" @ONLY)

# Translations, copied alongside so build/data is the plugin's whole data folder
file(GLOB EZIRL_LOCALES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/data/locale/*.ini")
foreach(_ini IN LISTS EZIRL_LOCALES)
    get_filename_component(_name "${_ini}" NAME)
    configure_file("${_ini}" "${CMAKE_CURRENT_BINARY_DIR}/data/locale/${_name}"
        COPYONLY)
endforeach()

if(WIN32)
    # ================================================================
    #  Windows: explicit dependency paths (set by build.ps1 or CI)
    # ================================================================
    set(OBS_SOURCE_DIR "" CACHE PATH "Path to obs-studio source tree (for headers)")
    set(OBS_LIB_DIR    "" CACHE PATH "Path to OBS import libraries (.lib)")
    set(FFMPEG_DIR     "" CACHE PATH "Path to FFmpeg dev package (include + lib)")
    set(QT6_DIR        "" CACHE PATH "Path to Qt6 dev package (include + lib)")

    add_library(obs_lib SHARED IMPORTED)
    set_target_properties(obs_lib PROPERTIES
        IMPORTED_IMPLIB "${OBS_LIB_DIR}/obs.lib"
    )

    add_library(obs_frontend SHARED IMPORTED)
    set_target_properties(obs_frontend PROPERTIES
        IMPORTED_IMPLIB "${OBS_LIB_DIR}/obs-frontend-api.lib"
    )

    add_library(w32_pthreads SHARED IMPORTED)
    set_target_properties(w32_pthreads PROPERTIES
        IMPORTED_IMPLIB "${OBS_LIB_DIR}/w32-pthreads.lib"
    )

    foreach(_qt_mod Core Gui Widgets)
        add_library(Qt6::${_qt_mod} SHARED IMPORTED)
        set_target_properties(Qt6::${_qt_mod} PROPERTIES
            IMPORTED_IMPLIB "${QT6_DIR}/lib/Qt6${_qt_mod}.lib"
        )
    endforeach()

    target_include_directories(ezirl PRIVATE
        "${OBS_SOURCE_DIR}/libobs"
        "${OBS_SOURCE_DIR}/frontend/api"
        "${OBS_SOURCE_DIR}/deps/w32-pthreads"
        "${FFMPEG_DIR}/include"
        "${QT6_DIR}/include"
        "${QT6_DIR}/include/QtCore"
        "${QT6_DIR}/include/QtGui"
        "${QT6_DIR}/include/QtWidgets"
    )

    target_link_libraries(ezirl
        obs_lib
        obs_frontend
        w32_pthreads
        ws2_32
        iphlpapi
        shell32
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        "${FFMPEG_DIR}/lib/avformat.lib"
        "${FFMPEG_DIR}/lib/avcodec.lib"
        "${FFMPEG_DIR}/lib/avutil.lib"
        "${FFMPEG_DIR}/lib/swscale.lib"
        "${FFMPEG_DIR}/lib/swresample.lib"
        "${FFMPEG_DIR}/lib/libcurl_imp.lib"
    )

    target_compile_definitions(ezirl PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(ezirl PRIVATE /Zc:__cplusplus /permissive- /utf-8)

elseif(APPLE)
    # ================================================================
    #  macOS: explicit dependency paths (set by CI)
    #
    #  OBS ships no pkg-config files on macOS, so we link straight
    #  against the dylibs inside OBS.app and take headers from a
    #  sparse checkout of the matching obs-studio tag. FFmpeg and Qt6
    #  come from obs-deps, so their install names line up with the
    #  copies OBS already loads at runtime.
    # ================================================================
    set(OBS_SOURCE_DIR "" CACHE PATH "Path to obs-studio source tree (for headers)")
    set(OBS_LIB_DIR    "" CACHE PATH "Path to dylibs extracted from OBS.app")
    set(FFMPEG_DIR     "" CACHE PATH "Path to macos-deps (headers only)")

    find_library(OBS_LIB obs
        PATHS "${OBS_LIB_DIR}" REQUIRED NO_DEFAULT_PATH)
    find_library(OBS_FRONTEND_LIB obs-frontend-api
        PATHS "${OBS_LIB_DIR}" REQUIRED NO_DEFAULT_PATH)

    # FFmpeg comes out of OBS.app as well: OBS ships version-stripped dylibs,
    # so only its own copies carry install names that resolve at load time.
    # obs-deps supplies the matching headers.
    foreach(_av avformat avcodec avutil swscale swresample)
        find_library(FFMPEG_${_av}_LIB ${_av}
            PATHS "${OBS_LIB_DIR}" REQUIRED NO_DEFAULT_PATH)
        list(APPEND _FFMPEG_LIBS "${FFMPEG_${_av}_LIB}")
    endforeach()

    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

    # Neither OBS nor obs-deps ships libcurl on macOS, so use the system one.
    # Its install name is absolute, so it always resolves at load time.
    find_package(CURL REQUIRED)

    target_include_directories(ezirl PRIVATE
        "${OBS_SOURCE_DIR}/libobs"
        "${OBS_SOURCE_DIR}/frontend/api"
        "${FFMPEG_DIR}/include"
    )

    target_link_libraries(ezirl
        "${OBS_LIB}"
        "${OBS_FRONTEND_LIB}"
        ${_FFMPEG_LIBS}
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        CURL::libcurl
    )

    # OBS loads plugins as .plugin bundles from
    # ~/Library/Application Support/obs-studio/plugins/
    set_target_properties(ezirl PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION plugin
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/Info.plist.in"
    )

    # A bundle's data folder is Contents/Resources
    target_sources(ezirl PRIVATE "${EZIRL_MANIFEST}" ${EZIRL_LOCALES})
    set_source_files_properties("${EZIRL_MANIFEST}" PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources)
    set_source_files_properties(${EZIRL_LOCALES} PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources/locale)

else()
    # ================================================================
    #  Linux
    #
    #  Headers come from a checkout of the targeted obs-studio tag, as on
    #  Windows and macOS. libobs.pc is unusable for plugins (it points at
    #  /usr/include instead of /usr/include/obs and forces -Werror), and
    #  distros may ship an older libobs than the one we target.
    #
    #  libobs and obs-frontend-api are deliberately not linked: libobs'
    #  soname carries the OBS major version (libobs.so.33), so linking would
    #  pin the plugin to whatever OBS the build machine had. OBS has both
    #  loaded before it dlopens a plugin, so the symbols resolve at load.
    # ================================================================
    set(OBS_SOURCE_DIR "" CACHE PATH "Path to obs-studio source tree (for headers)")
    if(NOT OBS_SOURCE_DIR)
        message(FATAL_ERROR "Set OBS_SOURCE_DIR to an obs-studio checkout "
            "(libobs and frontend/api are enough)")
    endif()

    find_package(PkgConfig REQUIRED)
    pkg_check_modules(AVFORMAT REQUIRED IMPORTED_TARGET libavformat)
    pkg_check_modules(AVCODEC REQUIRED IMPORTED_TARGET libavcodec)
    pkg_check_modules(AVUTIL REQUIRED IMPORTED_TARGET libavutil)
    pkg_check_modules(SWSCALE REQUIRED IMPORTED_TARGET libswscale)
    pkg_check_modules(SWRESAMPLE REQUIRED IMPORTED_TARGET libswresample)

    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
    find_package(CURL REQUIRED)

    # obs-config.h includes this file, which OBS's own build generates; the
    # plugin uses none of its paths, so stand-in values are enough
    set(_OBSCONFIG_DIR "${CMAKE_CURRENT_BINARY_DIR}/obsconfig")
    file(WRITE "${_OBSCONFIG_DIR}/obsconfig.h"
        "#pragma once\n"
        "#define OBS_DATA_PATH \"../share/obs\"\n"
        "#define OBS_PLUGIN_PATH \"../lib/obs-modules\"\n"
        "#define OBS_PLUGIN_DESTINATION \"lib/obs-modules\"\n"
        "#define OBS_INSTALL_PREFIX \"/usr\"\n"
        "#define OBS_RELEASE_CANDIDATE 0\n"
        "#define OBS_BETA 0\n")

    target_include_directories(ezirl PRIVATE
        "${OBS_SOURCE_DIR}/libobs"
        "${OBS_SOURCE_DIR}/frontend/api"
        "${_OBSCONFIG_DIR}"
    )

    target_link_libraries(ezirl
        PkgConfig::AVFORMAT
        PkgConfig::AVCODEC
        PkgConfig::AVUTIL
        PkgConfig::SWSCALE
        PkgConfig::SWRESAMPLE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        CURL::libcurl
        pthread
    )

    # Install targets (OBS 33+ system plugin path; obs-plugins/ is legacy)
    include(GNUInstallDirs)
    install(TARGETS ezirl
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/obs-modules/plugins")
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/data/"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/obs/obs-modules/plugins/ezirl")
endif()

option(DEBUG_BUILD "Debug build: enable verbose plugin logging" OFF)

target_compile_definitions(ezirl PRIVATE
    PLUGIN_VERSION="${_PLUGIN_VER}"
    $<$<BOOL:${DEBUG_BUILD}>:DEBUG_BUILD>
)

set_target_properties(ezirl PROPERTIES PREFIX "")
