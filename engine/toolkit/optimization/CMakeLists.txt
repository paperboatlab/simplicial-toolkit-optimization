# The optional optimization toolkit: its manifest lets the engine discover this folder; it is
# a separate target because it depends on OSQP and NLopt. See include/paperboat/toolkit/optimization.hpp.

find_package(osqp QUIET CONFIG)
option(PAPERBOAT_WITH_OPTIMIZATION "Build the optimization toolkit package (paperboat::toolkit_optimization)" ON)
if(NOT PAPERBOAT_WITH_OPTIMIZATION)
  return()
endif()

if(osqp_FOUND)
  set(PAPERBOAT_OSQP_TARGET osqp::osqpstatic)
else()
  include(FetchContent)
  set(OSQP_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
  set(OSQP_BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)
  set(OSQP_BUILD_DEMO_EXE OFF CACHE BOOL "" FORCE)
  set(OSQP_BUILD_UNITTESTS OFF CACHE BOOL "" FORCE)
  # MATLAB-style `options.display = "iter"` prints the solver's table; OSQP gates it at
  # compile time, and only verbose solves print (the display option sets verbose).
  option(PAPERBOAT_OSQP_PRINTING "Compile OSQP's iteration printing" ON)
  set(OSQP_ENABLE_PRINTING ${PAPERBOAT_OSQP_PRINTING} CACHE BOOL "" FORCE)
  FetchContent_Declare(osqp
    URL https://github.com/osqp/osqp/archive/refs/tags/v1.0.0.tar.gz
    URL_HASH SHA256=dd6a1c2e7e921485697d5e7cdeeb043c712526c395b3700601f51d472a7d8e48
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(osqp)
  set(PAPERBOAT_OSQP_TARGET osqpstatic)
endif()

# NLopt 2.11.0 solves the nlp block everywhere (#19): natively, in a station's module and in JulixOptim's
# optimization.wasm, the same pin in each. Found when it is that version (paperboat's build image carries it,
# simplicial's build_wasm_deps.sh), else built from its pinned tarball: static, the library only, no contracted
# multiply-add (NLopt's own default too), so a native solve gives the module's bits.
find_package(NLopt 2.11.0 EXACT QUIET CONFIG)
if(NLopt_FOUND)
  set(PAPERBOAT_NLOPT_TARGET NLopt::nlopt)
else()
  include(FetchContent)
  set(_pb_shared "${BUILD_SHARED_LIBS}")
  set(BUILD_SHARED_LIBS OFF)
  foreach(binding PYTHON OCTAVE MATLAB GUILE JAVA SWIG FORTRAN TESTS)
    set(NLOPT_${binding} OFF)
  endforeach()
  FetchContent_Declare(nlopt
    URL https://github.com/stevengj/nlopt/archive/refs/tags/v2.11.0.tar.gz
    URL_HASH SHA256=53e552d83e9294d67db37f0f4a23f15933a9ef698485301a18b98b40004cf0de
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(nlopt)
  set(BUILD_SHARED_LIBS "${_pb_shared}")
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(nlopt PRIVATE -ffp-contract=off)
  endif()
  set(PAPERBOAT_NLOPT_TARGET nlopt)
endif()

# Ipopt is an option natively, where it is installed: a problem asks for it with "algorithm": "ipopt". It can't
# build for WebAssembly (its linear solvers are Fortran), so nothing else needs it.
find_path(PAPERBOAT_IPOPT_INCLUDE_DIR IpIpoptApplication.hpp PATH_SUFFIXES coin)
find_library(PAPERBOAT_IPOPT_LIBRARY ipopt)

# One folder per block: src/optimization/<block>/<block>.cpp. src/ holds the solver code the
# blocks wrap, and register.cpp.
file(GLOB PAPERBOAT_OPTIMIZATION_BLOCKS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/optimization/*/*.cpp")
add_library(paperboat_toolkit_optimization src/register.cpp src/solver.cpp src/nlp.cpp
  ${PAPERBOAT_OPTIMIZATION_BLOCKS})
add_library(paperboat::toolkit_optimization ALIAS paperboat_toolkit_optimization)
target_include_directories(paperboat_toolkit_optimization PUBLIC include PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(paperboat_toolkit_optimization
  PUBLIC paperboat::toolkit
  PRIVATE ${PAPERBOAT_OSQP_TARGET} ${PAPERBOAT_NLOPT_TARGET} paperboat_warnings)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  # the toolkit's own doubles (the finite differences, the expressions) follow the source, as in the module
  target_compile_options(paperboat_toolkit_optimization PRIVATE -ffp-contract=off)
endif()
if(PAPERBOAT_IPOPT_INCLUDE_DIR AND PAPERBOAT_IPOPT_LIBRARY)
  # Ubuntu's Ipopt headers want this from IpoptConfig.h, which they do not include.
  target_compile_definitions(paperboat_toolkit_optimization PRIVATE PAPERBOAT_HAS_IPOPT HAVE_CSTDDEF)
  target_include_directories(paperboat_toolkit_optimization PRIVATE ${PAPERBOAT_IPOPT_INCLUDE_DIR})
  target_link_libraries(paperboat_toolkit_optimization PRIVATE ${PAPERBOAT_IPOPT_LIBRARY})
endif()

if(PAPERBOAT_BUILD_TESTS)
  add_executable(paperboat_optimization_tests tests/solver_test.cpp)
  target_include_directories(paperboat_optimization_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(paperboat_optimization_tests PRIVATE paperboat_toolkit_optimization Catch2::Catch2WithMain)
  # the NLP problems NLopt and Ipopt are compared on, which CI also gives the module
  target_compile_definitions(paperboat_optimization_tests PRIVATE
    PAPERBOAT_OPTIMIZATION_PROBLEMS="${CMAKE_CURRENT_SOURCE_DIR}/tests/problems")
  add_test(NAME paperboat_optimization_tests COMMAND paperboat_optimization_tests)
  # the blocks in a Step flow, run by the core as a station runs them (QA of P8, B3)
  add_executable(paperboat_optimization_flow_tests tests/flow_test.cpp)
  target_link_libraries(paperboat_optimization_flow_tests PRIVATE paperboat_toolkit_optimization paperboat::core Catch2::Catch2WithMain)
  add_test(NAME paperboat_optimization_flow_tests COMMAND paperboat_optimization_flow_tests)
  # The C ABI that optimization.wasm exports (wasm/), built natively: CI compares its results with the module's.
  add_executable(paperboat_optimization_abi src/abi.cpp tests/abi_main.cpp)
  target_link_libraries(paperboat_optimization_abi PRIVATE paperboat_toolkit_optimization)
endif()
