# opt-03-nonlinear-design: a QP step with the optimization toolkit.
cmake_minimum_required(VERSION 3.25)
project(paperboat_opt_design LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT PAPERBOAT_ENGINE_DIR)
  foreach(dir
      "${CMAKE_CURRENT_LIST_DIR}/../../../../"          # installed: <paperboat>/engine
      "${CMAKE_CURRENT_LIST_DIR}/../../../../paperboat/engine")
    if(EXISTS "${dir}/CMakeLists.txt")
      set(PAPERBOAT_ENGINE_DIR "${dir}")
      break()
    endif()
  endforeach()
endif()
if(PAPERBOAT_ENGINE_DIR)
  set(PAPERBOAT_ENGINE_DIR "${PAPERBOAT_ENGINE_DIR}" CACHE PATH "Paperboat engine sources")
  add_subdirectory(${PAPERBOAT_ENGINE_DIR} paperboat EXCLUDE_FROM_ALL)
else()
  # An installed paperboat: its SDK, with the toolkits `paperboat package install` built as
  # paperboat::toolkit_<name> (paperboat#354).
  find_package(Paperboat 0.1 CONFIG REQUIRED)
  add_library(paperboat_warnings INTERFACE)
  target_link_libraries(paperboat_warnings INTERFACE paperboat::warnings)
endif()

# The toolkit: the engine's installed copy, or this repository's folder.
if(NOT TARGET paperboat::toolkit_optimization)
  foreach(dir
      "${PAPERBOAT_ENGINE_DIR}/toolkit/optimization"
      "${CMAKE_CURRENT_LIST_DIR}/../.."
      "${CMAKE_CURRENT_LIST_DIR}/../../engine/toolkit/optimization")
    if(EXISTS "${dir}/toolkit.toml")
      add_subdirectory("${dir}" opt-toolkit)
      break()
    endif()
  endforeach()
endif()
if(NOT TARGET paperboat::toolkit_optimization)
  message(FATAL_ERROR "The optimization toolkit is not installed (paperboat package install optimization)")
endif()

add_executable(paperboat-opt-design main.cpp)
target_link_libraries(paperboat-opt-design PRIVATE paperboat::core paperboat::toolkit_optimization paperboat_warnings)
target_compile_definitions(paperboat-opt-design PRIVATE
  PAPERBOAT_DESCRIPTOR="${CMAKE_CURRENT_SOURCE_DIR}/descriptor.toml")
