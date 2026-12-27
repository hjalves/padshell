cmake_minimum_required(VERSION 3.22)
project(padshell VERSION 0.0.7 LANGUAGES C CXX)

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

# libvterm, the terminal emulator behind the SSH app (as in Neovim). Its
# release tarball ships the generated tables, so the C files build as they are.
include(FetchContent)
FetchContent_Declare(libvterm
  URL https://launchpad.net/libvterm/trunk/v0.3/+download/libvterm-0.3.3.tar.gz
  URL_HASH SHA256=09156f43dd2128bd347cbeebe50d9a571d32c64e0cf18d211197946aff7226e0
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(libvterm)  # no CMakeLists.txt in it: just unpacked
file(GLOB VTERM_SOURCES ${libvterm_SOURCE_DIR}/src/*.c)
add_library(vterm STATIC ${VTERM_SOURCES})
target_include_directories(vterm PUBLIC ${libvterm_SOURCE_DIR}/include)
set_target_properties(vterm PROPERTIES C_STANDARD 99)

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
  src/overlay.cpp
  src/textbuffer.cpp
  src/gemini/url.cpp
  src/gemini/gemtext.cpp
  src/gemini/bookmarks.cpp
  src/gemini/gempub.cpp
  src/zip.cpp
  src/highlight.cpp
  src/gemini/client.cpp
  src/gemini/identity.cpp
  src/skin.cpp
  src/skins/appicons.cpp
  src/skins/backgrounds.cpp
  src/skins/block.cpp
  src/skins/fallscene.cpp
  src/skins/gamescene.cpp
  src/skins/flat.cpp
  src/skins/homescene.cpp
  src/skins/hud.cpp
  src/skins/deck.cpp
  src/skins/page.cpp
  src/skins/paper.cpp
  src/skins/pebble.cpp
  src/skins/rail.cpp
  src/skins/settings.cpp
  src/apps/browser.cpp
  src/apps/tutor.cpp
  src/apps/words.cpp
  src/apps/game.cpp
  src/apps/letterset.cpp
  src/apps/games/countdown.cpp
  src/apps/games/hidden.cpp
  src/apps/games/lanes.cpp
  src/apps/games/spellbook.cpp
  src/games.cpp
  src/apps/radio.cpp
  src/radio.cpp
  src/term.cpp
  src/ssh/session.cpp
  src/ssh/connections.cpp
  src/irc/message.cpp
  src/irc/client.cpp
  src/irc/conn.cpp
  src/skins/termscene.cpp
  src/skins/chatscene.cpp
  src/skins/launcherscene.cpp
  src/skins/tui.cpp
  src/skins/window.cpp
  src/skins/helpscene.cpp
  src/skins/filesscene.cpp
  src/help.cpp
  src/apps/ssh.cpp
  src/apps/connections.cpp
  src/apps/irc.cpp
  src/apps/files.cpp
  src/apps/weather.cpp
  src/weather.cpp
  src/json.cpp
  src/https.cpp
  src/skins/weatherscene.cpp
  src/apps/fileutil.cpp
)
target_compile_options(padshell PRIVATE ${PADSHELL_WARNINGS})
target_link_libraries(padshell PRIVATE ZLIB::ZLIB vterm)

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
  # libssh2 from the portlibs, built on the same mbedtls.
  target_link_libraries(padshell PRIVATE ssh2 mbedtls mbedx509 mbedcrypto ${SDL_STATIC_LIBRARIES})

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

  pkg_check_modules(SSH2 REQUIRED IMPORTED_TARGET libssh2)
  target_link_libraries(padshell PRIVATE PkgConfig::SDL PkgConfig::SSH2 m mbedtls Threads::Threads)

  # Command-line fetcher for testing the Gemini client: gemfetch <url>
  add_executable(gemfetch tools/gemfetch.cpp src/gemini/url.cpp src/gemini/client.cpp src/gemini/identity.cpp)
  target_link_libraries(gemfetch PRIVATE mbedtls Threads::Threads)
  target_compile_options(gemfetch PRIVATE ${PADSHELL_WARNINGS})
  target_sources(padshell PRIVATE src/sheet.cpp)  # the contact sheet (tools/contact-sheet.sh)
  # Desktop reads assets from <build>/romfs, mirroring romfs:/ on the Switch.
  add_custom_command(TARGET padshell POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/romfs $<TARGET_FILE_DIR:padshell>/romfs)
  if(APPLE)
    set_property(TARGET padshell APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/icon/dock.png)
    add_custom_command(TARGET padshell POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              ${CMAKE_CURRENT_SOURCE_DIR}/icon/dock.png $<TARGET_FILE_DIR:padshell>/romfs/dock.png)
  endif()

  enable_testing()
  add_executable(padshell_tests tests/tests.cpp src/textbuffer.cpp src/multitap.cpp src/tutor.cpp src/fall.cpp src/games.cpp src/qr.cpp src/netload.cpp src/radio.cpp src/skin.cpp src/gfx.cpp src/image.cpp
    src/zip.cpp src/gemini/url.cpp src/gemini/gemtext.cpp src/gemini/bookmarks.cpp src/gemini/gempub.cpp src/highlight.cpp src/gemini/identity.cpp src/term.cpp src/ssh/session.cpp src/ssh/connections.cpp src/apps/fileutil.cpp
    src/irc/message.cpp src/irc/client.cpp src/json.cpp src/https.cpp src/weather.cpp)
  target_link_libraries(padshell_tests PRIVATE PkgConfig::SDL PkgConfig::SSH2 m mbedtls ZLIB::ZLIB Threads::Threads vterm)
  target_compile_options(padshell_tests PRIVATE ${PADSHELL_WARNINGS})
  add_dependencies(padshell_tests padshell_version)
  target_include_directories(padshell_tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  add_test(NAME padshell_tests COMMAND padshell_tests)
endif()
