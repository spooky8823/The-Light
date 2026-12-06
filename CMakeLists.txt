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

# raylib loads glTF/GLB at runtime, not FBX. Convert the authored FBX to GLB
# when Blender is available; CI installs Blender so release packages include James.
find_program(BLENDER_EXECUTABLE
  NAMES blender blender.exe Blender
  HINTS
    "$ENV{ProgramFiles}/Blender Foundation/Blender 5.3"
    "$ENV{ProgramFiles}/Blender Foundation/Blender 5.2"
    "$ENV{ProgramFiles}/Blender Foundation/Blender 4.5"
    "$ENV{ProgramFiles}/Blender Foundation/Blender 4.4"
    "/Applications/Blender.app/Contents/MacOS"
    "/opt/homebrew/bin"
    "/usr/bin"
  PATH_SUFFIXES "Blender 5.3" "Blender 5.2" "Blender 4.5" "Blender 4.4")
set(JAMES_GLB "${CMAKE_BINARY_DIR}/generated/models/james.glb")
if(BLENDER_EXECUTABLE AND EXISTS "${CMAKE_SOURCE_DIR}/assets/models/james.fbx")
  add_custom_command(
    OUTPUT "${JAMES_GLB}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/generated/models"
    COMMAND "${BLENDER_EXECUTABLE}" --background --python "${CMAKE_SOURCE_DIR}/tools/convert_fbx_to_glb.py" -- "${CMAKE_SOURCE_DIR}/assets/models/james.fbx" "${JAMES_GLB}"
    COMMAND ${CMAKE_COMMAND} -DGLB_PATH="${JAMES_GLB}" -P "${CMAKE_SOURCE_DIR}/tools/verify_glb.cmake"
    DEPENDS "${CMAKE_SOURCE_DIR}/assets/models/james.fbx" "${CMAKE_SOURCE_DIR}/tools/convert_fbx_to_glb.py"
    COMMENT "Converting James FBX to runtime GLB"
    VERBATIM)
  add_custom_target(james_model_asset DEPENDS "${JAMES_GLB}")
else()
  message(FATAL_ERROR "James FBX build is mandatory: install Blender and ensure assets/models/james.fbx exists. Refusing to build a game that silently uses the procedural character.")
endif()

add_executable(thelight src/main.cpp)
target_link_libraries(thelight PRIVATE raylib)
if(MSVC)
  target_compile_options(thelight PRIVATE /W3)
else()
  target_compile_options(thelight PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TARGET james_model_asset)
  add_dependencies(thelight james_model_asset)
endif()

# Memory safety: ASan + UBSan in Debug builds
if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT MSVC)
  target_compile_options(thelight PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(thelight PRIVATE -fsanitize=address,undefined)
endif()

# Package runtime assets beside the executable. Copy the converted GLB after
# the source assets so the generated runtime model is always the packaged one.
add_custom_command(TARGET thelight POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:thelight>/assets"
  VERBATIM)
if(TARGET james_model_asset)
  add_custom_command(TARGET thelight POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:thelight>/assets/models"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${JAMES_GLB}" "$<TARGET_FILE_DIR:thelight>/assets/models/james.glb"
    VERBATIM)
endif()
