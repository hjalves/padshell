cmake_minimum_required(VERSION 3.22)
project(padshell VERSION 0.0.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PADSHELL_AUTHOR "padshell" CACHE STRING "Author shown in the Switch homebrew menu")
option(PADSHELL_WERROR "Treat compiler warnings as errors (CI)" OFF)
set(PADSHELL_SANITIZE "" CACHE STRING "Desktop sanitizers, e.g. address,undefined (CI)")

set(PADSHELL_WARNINGS -Wall -Wextra)
if(PADSHELL_WERROR)
  list(APPEND PADSHELL_WARNINGS -Werror)
endif()
if(PADSHELL_SANITIZE AND NOT NINTENDO_SWITCH)
  # Set before any target (including mbedtls) so everything is instrumented.
  add_compile_options(-fsanitize=${PADSHELL_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${PADSHELL_SANITIZE})
endif()

find_package(PkgConfig REQUIRED)
if(NINTENDO_SWITCH)
  # Switch portlibs are static: pull in SDL's transitive deps too.
  set(PKG_CONFIG_ARGN --static)
endif()
pkg_check_modules(SDL REQUIRED IMPORTED_TARGET sdl2 SDL2_ttf SDL2_image libmpg123)
find_package(ZLIB REQUIRED)  # nxlink transfers are zlib-compressed

add_executable(padshell
  src/main.cpp
  src/gfx.cpp
  src/image.cpp
  src/multitap.cpp
  src/tutor.cpp
  src/fall.cpp
  src/qr.cpp
  src/netload.cpp
  src/platform.cpp
  src/shell.cpp
  src/textbuffer.cpp
  src/gemini/url.cpp
  src/gemini/gemtext.cpp
  src/gemini/client.cpp
  src/gemini/identity.cpp
  src/skin.cpp
  src/skins/backgrounds.cpp
  src/skins/block.cpp
  src/skins/fallscene.cpp
  src/skins/flat.cpp
  src/skins/homescene.cpp
  src/skins/hud.cpp
  src/skins/page.cpp
  src/skins/settings.cpp
  src/apps/editor.cpp
  src/apps/browser.cpp
  src/apps/tutor.cpp
  src/apps/radio.cpp
  src/radio.cpp
)
target_compile_options(padshell PRIVATE ${PADSHELL_WARNINGS})
target_link_libraries(padshell PRIVATE ZLIB::ZLIB)

# The version shown in the settings, from `git describe` at build time.
add_custom_target(padshell_version
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/generated/version.h
          -DFALLBACK=${PROJECT_VERSION} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h)
add_dependencies(padshell padshell_version)
target_include_directories(padshell PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

if(NINTENDO_SWITCH)
  # The IMPORTED_TARGET doesn't carry the --static extras; link them directly.
  target_include_directories(padshell PRIVATE ${SDL_STATIC_INCLUDE_DIRS})
  target_compile_options(padshell PRIVATE ${SDL_STATIC_CFLAGS_OTHER})
  target_link_directories(padshell PRIVATE ${SDL_STATIC_LIBRARY_DIRS})
  target_link_libraries(padshell PRIVATE mbedtls mbedx509 mbedcrypto ${SDL_STATIC_LIBRARIES})

  nx_generate_nacp(padshell.nacp
    NAME "padshell"
    AUTHOR "${PADSHELL_AUTHOR}"
    VERSION "${PROJECT_VERSION}"
  )
  nx_create_nro(padshell
    NACP padshell.nacp
    ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon/icon.jpg  # 256x256, made from icon/icon.svg
    ROMFS ${CMAKE_CURRENT_SOURCE_DIR}/romfs
  )
else()
  # The Switch ships mbedtls 2.28; build the same version for desktop so the
  # TLS code compiles unchanged (distros now ship 3.x/4.x with another API).
  include(FetchContent)
  set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/archive/refs/tags/v2.28.10.tar.gz
    URL_HASH SHA256=0f2e0525903a89ae1d39ce439d858be66933bda54c5b6102b72a29ed8fe7c088
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(mbedtls)
  find_package(Threads REQUIRED)

  target_link_libraries(padshell PRIVATE PkgConfig::SDL m mbedtls Threads::Threads)

  # Command-line fetcher for testing the Gemini client: gemfetch <url>
  add_executable(gemfetch tools/gemfetch.cpp src/gemini/url.cpp src/gemini/client.cpp src/gemini/identity.cpp)
  target_link_libraries(gemfetch PRIVATE mbedtls Threads::Threads)
  target_compile_options(gemfetch PRIVATE ${PADSHELL_WARNINGS})
  # Desktop reads assets from <build>/romfs, mirroring romfs:/ on the Switch.
  add_custom_command(TARGET padshell POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/romfs $<TARGET_FILE_DIR:padshell>/romfs)

  enable_testing()
  add_executable(padshell_tests tests/tests.cpp src/textbuffer.cpp src/multitap.cpp src/tutor.cpp src/fall.cpp src/qr.cpp src/netload.cpp src/radio.cpp src/skin.cpp src/gfx.cpp src/image.cpp
    src/gemini/url.cpp src/gemini/gemtext.cpp src/gemini/identity.cpp)
  target_link_libraries(padshell_tests PRIVATE PkgConfig::SDL m mbedtls ZLIB::ZLIB Threads::Threads)
  target_compile_options(padshell_tests PRIVATE ${PADSHELL_WARNINGS})
  add_dependencies(padshell_tests padshell_version)
  target_include_directories(padshell_tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  add_test(NAME padshell_tests COMMAND padshell_tests)
endif()
