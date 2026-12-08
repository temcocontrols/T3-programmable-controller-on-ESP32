cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The vendor ISP tool only accepts images whose app descriptor looks like a
# Temco application, so the bootstrap installer carries the same project name
# and version shape as the main firmware.
set(PROJECT_VER "69.09")
project(temco_app)
