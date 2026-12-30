# Updraft for RISC OS 5 (docs/old-systems.md): the application folder !Updraft, with the window and the engine in one program. A project of its own,
# because it needs a compiler of its own: tools/riscos/build.sh builds it.
cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/UpdraftVersion.cmake")
project(UpdraftRiscOS VERSION ${UPDRAFT_RELEASE} LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/LegacyCore.cmake")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

file(GLOB _sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
add_executable(updraft ${_sources})
target_link_libraries(updraft PRIVATE updraft_legacy_core)
target_compile_options(updraft PRIVATE -Wall -Wextra)
target_compile_definitions(updraft PRIVATE UPDRAFT_PLATFORM="riscos-arm")

# !Updraft as other systems keep it, with the types of its files at the end of their names.
set(_app "${CMAKE_CURRENT_BINARY_DIR}/!Updraft")
file(GLOB _app_files CONFIGURE_DEPENDS app/*)
add_custom_command(TARGET updraft POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:updraft>
  COMMAND ${CMAKE_COMMAND} -E make_directory "${_app}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_app_files} "${_app}"
  COMMAND ${RISCOS_ELF2AIF} -e $<TARGET_FILE:updraft> "${_app}/!RunImage,ff8")
updraft_old_roots(updraft "${_app}")
