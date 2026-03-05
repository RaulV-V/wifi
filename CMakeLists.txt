# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# Build only components required by this project dependency graph.
# This avoids compiling unrelated IDF components (e.g. esp_lcd) on this app.
set(MINIMAL_BUILD ON)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(wifitest)
