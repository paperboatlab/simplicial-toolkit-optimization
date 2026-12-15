# ipopt.cmake on its own, for tests/ipopt-lookup.sh: says what it found.
cmake_minimum_required(VERSION 3.20)
project(ipopt_lookup LANGUAGES NONE)
include(${CMAKE_CURRENT_LIST_DIR}/../../ipopt.cmake)
message(STATUS "ipopt-include=${PAPERBOAT_IPOPT_INCLUDE_DIR}")
message(STATUS "ipopt-library=${PAPERBOAT_IPOPT_LIBRARY}")
