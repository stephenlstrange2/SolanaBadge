cmake_minimum_required(VERSION 3.16.0)

# Shared hardware components live at the repository root.
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(datalogger)
