cmake_minimum_required(VERSION 3.16.0)
# The firmware version lives in version.txt (bumped by release-please). It becomes
# the app image's version, which link.c reports and the OTA check reads.
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/version.txt PROJECT_VER LIMIT_COUNT 1)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fuji-recipe-remote)
