# ESP-IDF test firmware for SimulIDE's ESP32-S3 (Arduino Nano ESP32). One test per build:
#   ../build_firmware.sh gpio     ->  build/gpio/  (an ESP-IDF build folder SimulIDE can load)
# The test is picked with -D TEST=<name>, which compiles main/test_<name>.c.
cmake_minimum_required(VERSION 3.22)
set(COMPONENTS main)
set(ENV{SIMULIDE_TEST} "${TEST}")   # main/CMakeLists.txt's requirements scan can't see TEST
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(simulide-esp32-test LANGUAGES C)
