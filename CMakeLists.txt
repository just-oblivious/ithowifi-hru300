cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The parser is recursive. Its own limit of 1000 is far more than the stack of a task can take.
idf_build_set_property(COMPILE_DEFINITIONS "CJSON_NESTING_LIMIT=8" APPEND)
project(ithowifi-hru300)
