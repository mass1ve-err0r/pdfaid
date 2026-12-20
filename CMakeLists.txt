cmake_minimum_required(VERSION 4.4)

project(pdfaid
        VERSION 1.0.0
        LANGUAGES C CXX
)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Saucer v8 requires C++23; C++20 alone cannot compile its native API.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(saucer_no_compiler_version_check ON CACHE BOOL "" FORCE)
set(saucer_static ON CACHE BOOL "" FORCE)
set(saucer_examples OFF CACHE BOOL "" FORCE)
set(saucer_tests OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
        saucer
        GIT_REPOSITORY https://github.com/saucer/saucer.git
        GIT_TAG v8.0.5
        GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(saucer)

FetchContent_Declare(
        saucer-desktop
        GIT_REPOSITORY https://github.com/saucer/desktop.git
        GIT_TAG main
        GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(saucer-desktop)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(BUILD_DOC OFF CACHE BOOL "" FORCE)
set(USE_IMPLICIT_CRYPTO OFF CACHE BOOL "" FORCE)
set(REQUIRE_CRYPTO_NATIVE ON CACHE BOOL "" FORCE)
set(REQUIRE_CRYPTO_OPENSSL OFF CACHE BOOL "" FORCE)
set(REQUIRE_CRYPTO_GNUTLS OFF CACHE BOOL "" FORCE)
set(STATIC_JPEG ON CACHE BOOL "" FORCE)
set(ZOPFLI OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
        qpdf
        GIT_REPOSITORY https://github.com/qpdf/qpdf.git
        GIT_TAG v12.4.2
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(qpdf)
get_target_property(QPDF_LIBRARY_TYPE libqpdf TYPE)
if(NOT QPDF_LIBRARY_TYPE STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "Expected QPDF to be a static library")
endif()

# Build the Vue SPA at configure time so Saucer's embedding step can
# enumerate the complete current set of output files.
if(WIN32)
    find_program(NPM_EXECUTABLE NAMES npm.cmd REQUIRED)
else()
    find_program(NPM_EXECUTABLE NAMES npm REQUIRED)
endif()

set(FRONTEND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/frontend")
set(FRONTEND_DIST_DIR "${FRONTEND_DIR}/dist")

file(GLOB_RECURSE FRONTEND_SOURCES CONFIGURE_DEPENDS
        "${FRONTEND_DIR}/src/*"
        "${FRONTEND_DIR}/index.html"
        "${FRONTEND_DIR}/vite.config.js"
        "${FRONTEND_DIR}/package.json"
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FRONTEND_SOURCES})

execute_process(
        COMMAND ${NPM_EXECUTABLE} install --no-audit --no-fund
        WORKING_DIRECTORY "${FRONTEND_DIR}"
        COMMAND_ERROR_IS_FATAL ANY
)
execute_process(
        COMMAND ${NPM_EXECUTABLE} run build
        WORKING_DIRECTORY "${FRONTEND_DIR}"
        COMMAND_ERROR_IS_FATAL ANY
)

file(GLOB_RECURSE APPLICATION_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)
add_executable(${PROJECT_NAME} ${APPLICATION_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(APPLE)
    set(APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.icns")

    set_target_properties(${PROJECT_NAME} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_ICON_FILE "icon.icns"
    )

    set_source_files_properties(${APP_ICON} PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources"
    )

    target_sources(${PROJECT_NAME} PRIVATE ${APP_ICON})
elseif(WIN32)
    enable_language(RC)

    target_include_directories(${PROJECT_NAME} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    )

    target_sources(${PROJECT_NAME} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.rc"
    )
endif()

if(APPLE)
    set_target_properties(${PROJECT_NAME} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME "PDFAid"
            MACOSX_BUNDLE_GUI_IDENTIFIER "software.baig.oss.pdfaid"
    )
endif()

saucer_embed(
        "${FRONTEND_DIST_DIR}"
        DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/embedded"
        TARGET ${PROJECT_NAME}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
        saucer::saucer
        saucer::desktop
        saucer::embedded
        libqpdf
)
