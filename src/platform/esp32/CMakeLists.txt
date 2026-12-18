# ESP-IDF project root for the device build; the desktop build is the CMakeLists.txt
# at the top of the repo. Run from this directory:
#   idf.py set-target esp32
#   idf.py -p /dev/ttyUSB0 build flash monitor
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(firemonitor)
