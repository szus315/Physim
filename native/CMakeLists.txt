cmake_minimum_required(VERSION 3.22)
project(physim_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(PHYSIM_BUILD_ADDON "Build the Node-API addon" ON)
option(PHYSIM_BUILD_CORE_TEST "Build the standalone physics core test" OFF)
option(PHYSIM_BUILD_BENCHMARK "Build the headless physics benchmark runner" OFF)

include(FetchContent)
FetchContent_Declare(
  box2d
  GIT_REPOSITORY https://github.com/erincatto/box2d.git
  GIT_TAG v3.2.0
  GIT_SHALLOW TRUE
  GIT_PROGRESS TRUE
)
set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(box2d)

FetchContent_Declare(
  quickjs
  GIT_REPOSITORY https://github.com/quickjs-ng/quickjs.git
  GIT_TAG v0.19.0
  GIT_SHALLOW TRUE
  GIT_PROGRESS TRUE
)
set(QJS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(quickjs)

# Keep the fetched tree on v3.2.0 and apply the current repo patch revision.
set(PHYSIM_BOX2D_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/box2d-3.2.0-substep-callback.patch")
set(PHYSIM_BOX2D_PATCH_MARK "${box2d_SOURCE_DIR}/include/box2d/box2d.h")
set(PHYSIM_BOX2D_PATCH_REV "PHYSIM_BOX2D_PATCH 2")
file(READ "${PHYSIM_BOX2D_PATCH_MARK}" PHYSIM_BOX2D_HEADER)
if(NOT PHYSIM_BOX2D_HEADER MATCHES "${PHYSIM_BOX2D_PATCH_REV}")
  find_package(Git REQUIRED)
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse --is-inside-work-tree
    WORKING_DIRECTORY "${box2d_SOURCE_DIR}"
    RESULT_VARIABLE PHYSIM_BOX2D_GIT_RESULT
    OUTPUT_QUIET
    ERROR_QUIET
  )
  if(PHYSIM_BOX2D_GIT_RESULT EQUAL 0)
    execute_process(
      COMMAND "${GIT_EXECUTABLE}" checkout --
        include/box2d/box2d.h
        include/box2d/types.h
        src/body.c
        src/physics_world.c
        src/physics_world.h
        src/solver.c
      WORKING_DIRECTORY "${box2d_SOURCE_DIR}"
      RESULT_VARIABLE PHYSIM_BOX2D_RESET_RESULT
    )
    if(NOT PHYSIM_BOX2D_RESET_RESULT EQUAL 0)
      message(FATAL_ERROR "Failed to restore Box2D v3.2.0 sources before applying the Physim patch")
    endif()
  elseif(PHYSIM_BOX2D_HEADER MATCHES "b2World_SetSubStepCallback")
    message(FATAL_ERROR "Box2D sources are patched, but the current Physim patch revision cannot be restored")
  endif()
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --whitespace=nowarn "${PHYSIM_BOX2D_PATCH}"
    WORKING_DIRECTORY "${box2d_SOURCE_DIR}"
    RESULT_VARIABLE PHYSIM_BOX2D_PATCH_RESULT
  )
  if(NOT PHYSIM_BOX2D_PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to apply Box2D substep callback patch")
  endif()
endif()

add_library(physim_core STATIC
  src/physics_world.cpp
  src/physics_joints.cpp
  src/physics_ops.cpp
  src/polygon_geometry.cpp
  src/physics_figures.cpp
  src/physics_events.cpp
  src/physics_runtime.cpp
  src/physics_scripts.cpp
  src/script_runtime.cpp
  src/demo_scene.cpp
  src/simulation.cpp
  src/snapshot.cpp
  src/workers.cpp
  src/scenario.cpp
  src/benchmark.cpp
)
target_include_directories(physim_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(physim_core PUBLIC box2d qjs)
target_compile_features(physim_core PUBLIC cxx_std_20)
if(WIN32)
  target_link_libraries(physim_core PUBLIC psapi advapi32)
endif()

if(MSVC)
  target_compile_options(physim_core PRIVATE /W4 /permissive- /fp:precise /EHsc)
  target_compile_options(box2d PRIVATE /fp:precise)
else()
  target_compile_options(physim_core PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

if(PHYSIM_BUILD_CORE_TEST)
  add_executable(physim_core_test src/core_test.cpp)
  target_include_directories(physim_core_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(physim_core_test PRIVATE physim_core)
  if(MSVC)
    target_compile_options(physim_core_test PRIVATE /W4 /permissive- /fp:precise /EHsc)
  endif()
endif()

if(PHYSIM_BUILD_BENCHMARK)
  add_executable(physim_benchmark src/benchmark_main.cpp)
  target_link_libraries(physim_benchmark PRIVATE physim_core)
  if(MSVC)
    target_compile_options(physim_benchmark PRIVATE /W4 /permissive- /fp:precise /EHsc)
  endif()
  add_executable(physim_scripting_benchmark src/scripting_benchmark.cpp)
  target_link_libraries(physim_scripting_benchmark PRIVATE physim_core)
  if(MSVC)
    target_compile_options(physim_scripting_benchmark PRIVATE /W4 /permissive- /fp:precise /EHsc)
  endif()
endif()

if(PHYSIM_BUILD_ADDON)
  if(NOT DEFINED CMAKE_JS_VERSION)
    message(FATAL_ERROR "The Node-API addon must be built through cmake-js.")
  endif()

  add_compile_definitions(NAPI_VERSION=8 NAPI_CPP_EXCEPTIONS)
  set(NODE_ADDON_API_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../node_modules/node-addon-api")

  add_library(${PROJECT_NAME} SHARED src/addon.cpp ${CMAKE_JS_SRC})
  set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "" SUFFIX ".node")
  target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_JS_INC}
    ${NODE_ADDON_API_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_link_libraries(${PROJECT_NAME} PRIVATE ${CMAKE_JS_LIB} physim_core)
  target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_20)

  if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /fp:precise /EHsc)
  endif()

  if(MSVC AND CMAKE_JS_NODELIB_DEF AND CMAKE_JS_NODELIB_TARGET)
    execute_process(COMMAND ${CMAKE_AR} /def:${CMAKE_JS_NODELIB_DEF} /out:${CMAKE_JS_NODELIB_TARGET} ${CMAKE_STATIC_LINKER_FLAGS})
  endif()
endif()
