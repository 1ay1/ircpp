# ircpp — an IRC client in C++, drawn with mayag
#
# mayag needs C++26. On macOS use Homebrew's upstream clang:
#
#   cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++
#   cmake --build build
#   build/ircpp-gallery                              # live window
#   build/ircpp-gallery --png out.png --scene main   # a screenshot
#   ctest --test-dir build                           # headless checks
cmake_minimum_required(VERSION 3.25)
project(ircpp VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mayag/CMakeLists.txt")
  message(FATAL_ERROR "mayag is missing: run `git submodule update --init --recursive`")
endif()

set(MAYAG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(MAYAG_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(MAYAG_INSTALL        OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/mayag EXCLUDE_FROM_ALL)

# the widget kit: header-only, like mayag's own widgets
add_library(ircpp_ui INTERFACE)
add_library(ircpp::ui ALIAS ircpp_ui)
target_include_directories(ircpp_ui INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ircpp_ui INTERFACE mayag::mayag)

add_executable(ircpp-gallery examples/gallery.cpp)
target_link_libraries(ircpp-gallery PRIVATE ircpp::ui)

add_executable(ircpp-tests tests/tests.cpp)
target_link_libraries(ircpp-tests PRIVATE ircpp::ui)

enable_testing()
add_test(NAME widgets COMMAND ircpp-tests)
add_test(NAME gallery-headless COMMAND ircpp-gallery --headless)
