cmake_minimum_required(VERSION 3.20)
project(TheLight LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(raylib GIT_REPOSITORY https://github.com/raysan5/raylib.git GIT_TAG 5.5 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(raylib)

# James is authored as GLB and loaded directly by raylib at runtime.
# Require the committed asset so builds never silently ship without the character.
set(JAMES_GLB "${CMAKE_SOURCE_DIR}/assets/models/james.glb")
if(NOT EXISTS "${JAMES_GLB}")
  message(FATAL_ERROR "Required James model is missing: ${JAMES_GLB}")
endif()
file(SIZE "${JAMES_GLB}" JAMES_GLB_SIZE)
if(JAMES_GLB_SIZE LESS 1024)
  message(FATAL_ERROR "James GLB is unexpectedly small (${JAMES_GLB_SIZE} bytes): ${JAMES_GLB}")
endif()

# The truck is a committed GLB too. The game still runs if it cannot be loaded, but a build that silently
# ships without it would be a mistake, so fail the configure step instead.
set(TRUCK_GLB "${CMAKE_SOURCE_DIR}/assets/models/james_truck.glb")
if(NOT EXISTS "${TRUCK_GLB}")
  message(FATAL_ERROR "Required truck model is missing: ${TRUCK_GLB}")
endif()
file(SIZE "${TRUCK_GLB}" TRUCK_GLB_SIZE)
if(TRUCK_GLB_SIZE LESS 1024)
  message(FATAL_ERROR "Truck GLB is unexpectedly small (${TRUCK_GLB_SIZE} bytes): ${TRUCK_GLB}")
endif()

add_executable(thelight src/main.cpp)
target_link_libraries(thelight PRIVATE raylib)
# cgltf.h ships inside raylib's source tree; character.hpp and truck.hpp use it to read joint / part transforms
target_include_directories(thelight PRIVATE ${raylib_SOURCE_DIR}/src/external)

# Windows: no console window in Release builds (Debug keeps one for development).
# The entry point stays main(), so no WinMain is needed. Logs go to thelight.log next to the exe.
if(WIN32)
  if(MSVC)
    target_link_options(thelight PRIVATE $<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS> $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>)
  else()
    target_link_options(thelight PRIVATE $<$<NOT:$<CONFIG:Debug>>:-mwindows>)
  endif()
endif()
if(MSVC)
  target_compile_options(thelight PRIVATE /W3)
else()
  target_compile_options(thelight PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Memory safety: ASan + UBSan in Debug builds
if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT MSVC)
  target_compile_options(thelight PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(thelight PRIVATE -fsanitize=address,undefined)
endif()

# Package runtime assets beside the executable, including the committed James and truck GLBs.
add_custom_command(TARGET thelight POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:thelight>/assets"
  VERBATIM)