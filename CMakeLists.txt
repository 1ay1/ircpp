# ircpp — an IRC client in C++26, drawn with mayag
#
# mayag needs C++26. On macOS use Homebrew's upstream clang:
#
#   cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++
#   cmake --build build
#   build/ircpp                                      # the client
#   build/ircpp-gallery --png out.png --scene main   # a screenshot of any window
#   ctest --test-dir build                           # every check
#
# The layers, each a target that only sees the ones below it:
#
#   ircpp::irc    the protocol: messages, formatting, ISUPPORT     (headers, no deps)
#   ircpp::core   the client: servers, sessions, commands, events  (no I/O, no UI)
#   ircpp::net    the socket: TCP, TLS, flood control             (POSIX, OpenSSL)
#   ircpp::ui     the widget kit                                   (mayag)
#   ircpp         the program that wires them together
cmake_minimum_required(VERSION 3.25)
project(ircpp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(IRCPP_TLS "TLS connections (needs OpenSSL)" ON)
option(IRCPP_PCH "precompile mayag's headers (most of every build is parsing them)" ON)

# ccache, when it's installed: a rebuild after a branch switch or a clean is
# a cache hit. The sloppiness lets it cache translation units that use a PCH.
find_program(IRCPP_CCACHE ccache)
if(IRCPP_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  set(CMAKE_CXX_COMPILER_LAUNCHER
      "${CMAKE_COMMAND};-E;env;CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime;${IRCPP_CCACHE}")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mayag/CMakeLists.txt")
  message(FATAL_ERROR "mayag is missing: run `git submodule update --init --recursive`")
endif()

set(MAYAG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(MAYAG_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(MAYAG_INSTALL        OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/mayag EXCLUDE_FROM_ALL)

set(ircpp_warnings
  $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion -Wno-missing-designated-field-initializers>)

# ── ircpp::irc — the protocol ─────────────────────────────────────────────
add_library(ircpp_irc INTERFACE)
add_library(ircpp::irc ALIAS ircpp_irc)
target_include_directories(ircpp_irc INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ircpp_irc INTERFACE cxx_std_26)

# ── ircpp::core — the client state machine ───────────────────────────────
add_library(ircpp_core STATIC src/core/client.cpp src/core/settings.cpp)
add_library(ircpp::core ALIAS ircpp_core)
target_link_libraries(ircpp_core PUBLIC ircpp::irc)
target_compile_options(ircpp_core PRIVATE ${ircpp_warnings})

# ── ircpp::net — the socket ──────────────────────────────────────────────
add_library(ircpp_net STATIC src/net/link.cpp)
add_library(ircpp::net ALIAS ircpp_net)
target_include_directories(ircpp_net PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_options(ircpp_net PRIVATE ${ircpp_warnings})
set(ircpp_have_tls 0)
if(IRCPP_TLS)
  if(APPLE AND NOT OPENSSL_ROOT_DIR)
    foreach(p /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
      if(EXISTS "${p}")
        set(OPENSSL_ROOT_DIR "${p}")
      endif()
    endforeach()
  endif()
  find_package(OpenSSL)
  if(OpenSSL_FOUND)
    target_link_libraries(ircpp_net PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    set(ircpp_have_tls 1)
  else()
    message(WARNING "OpenSSL not found: ircpp will only connect in plain text")
  endif()
endif()
target_compile_definitions(ircpp_net PRIVATE IRCPP_TLS=${ircpp_have_tls})

# ── ircpp::spell — the platform's spell checker ─────────────────────────────────
# macOS: NSSpellChecker (AppKit); elsewhere Enchant 2, opened at run time
add_library(ircpp_spell STATIC src/spell/native.cpp)
add_library(ircpp::spell ALIAS ircpp_spell)
target_include_directories(ircpp_spell PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_options(ircpp_spell PRIVATE ${ircpp_warnings})
if(APPLE)
  target_link_libraries(ircpp_spell PRIVATE "-framework AppKit" "-framework NaturalLanguage" objc)
elseif(WIN32)
  target_link_libraries(ircpp_spell PRIVATE ole32)
elseif(UNIX)
  target_link_libraries(ircpp_spell PRIVATE ${CMAKE_DL_LIBS})
endif()

# ── ircpp::ui — the widget kit (header-only, like mayag's own widgets) ────
add_library(ircpp_ui INTERFACE)
add_library(ircpp::ui ALIAS ircpp_ui)
target_link_libraries(ircpp_ui INTERFACE ircpp::irc mayag::mayag)
# the logo: assets/ircpp.svg as a string (<ircpp/logo_svg.hpp>)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/ircpp.svg")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/assets/ircpp.svg" IRCPP_LOGO_SVG)
configure_file(assets/logo_svg.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/ircpp/logo_svg.hpp" @ONLY)
target_include_directories(ircpp_ui INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# ── programs ─────────────────────────────────────────────────────────────
add_executable(ircpp app/main.cpp)
target_link_libraries(ircpp PRIVATE ircpp::core ircpp::net ircpp::spell ircpp::ui)

add_executable(ircpp-gallery examples/gallery.cpp)
target_link_libraries(ircpp-gallery PRIVATE ircpp::ui)

# ── tests ────────────────────────────────────────────────────────────────
add_executable(ircpp-core-tests tests/core_tests.cpp)
target_link_libraries(ircpp-core-tests PRIVATE ircpp::core ircpp::spell)
target_compile_options(ircpp-core-tests PRIVATE ${ircpp_warnings})

add_executable(ircpp-tests tests/tests.cpp)
target_link_libraries(ircpp-tests PRIVATE ircpp::ui)

# Every program includes all of mayag; parse it once per program.
if(IRCPP_PCH)
  foreach(t ircpp ircpp-gallery)
    target_precompile_headers(${t} PRIVATE <mayag/mayag.hpp> <mayag/backend/tiled.hpp> <string> <vector> <format>)
  endforeach()
  target_precompile_headers(ircpp-tests PRIVATE <mayag/mayag.hpp> <string> <vector> <format>)
endif()

enable_testing()
add_test(NAME core COMMAND ircpp-core-tests)
add_test(NAME widgets COMMAND ircpp-tests)
add_test(NAME gallery-headless COMMAND ircpp-gallery --headless)
add_test(NAME client-headless COMMAND ircpp --headless)
