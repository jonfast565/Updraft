# conventions: checks the C++ code against the conventions in CLAUDE.md and rewrites it (docs/conventions.md).
# A project of its own, because only it needs LLVM:
#   cmake -S tools/conventions -B build/conventions -G Ninja && cmake --build build/conventions
#   build/conventions/conventions check
cmake_minimum_required(VERSION 3.24)
project(UpdraftConventions LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
list(APPEND CMAKE_PREFIX_PATH /opt/homebrew/opt/llvm)
# Another version lays out code differently, and then two people undo each other's lines.
find_package(Clang REQUIRED CONFIG)
if(NOT LLVM_VERSION_MAJOR EQUAL 23)
  message(FATAL_ERROR "conventions needs LLVM 23, this is ${LLVM_PACKAGE_VERSION}")
endif()

add_library(conventions_core STATIC
  src/TokenKind.h src/Token.h src/TokenReader.cpp src/TokenReader.h src/ItemKind.h src/Item.h src/ItemParser.cpp src/ItemParser.h
  src/SourceFile.cpp src/SourceFile.h src/Project.cpp src/Project.h src/Survey.cpp src/Survey.h src/Settings.cpp src/Settings.h src/Formatter.cpp src/Formatter.h src/Braces.cpp src/Braces.h src/Statements.cpp src/Statements.h src/Statement.h src/Condition.cpp src/Condition.h src/Guards.cpp src/Guards.h src/Spacing.cpp src/Spacing.h
  src/Words.cpp src/Words.h src/ClassBody.cpp src/ClassBody.h src/BodyMover.cpp src/BodyMover.h src/Draft.h src/Splitter.cpp src/Splitter.h src/CodeWriter.cpp src/CodeWriter.h
  src/Includes.cpp src/Includes.h src/IncludeFixer.cpp src/IncludeFixer.h src/SourceLists.cpp src/SourceLists.h)
target_include_directories(conventions_core SYSTEM PUBLIC ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_include_directories(conventions_core PUBLIC src)
target_compile_options(conventions_core PUBLIC -fno-rtti -Wall -Wextra)
target_link_libraries(conventions_core PUBLIC clang-cpp LLVM)

add_executable(conventions src/main.cpp)
target_link_libraries(conventions PRIVATE conventions_core)

find_package(doctest REQUIRED)
enable_testing()
add_executable(conventions_test test/Main.cpp test/TstFormatter.cpp test/TstSpacing.cpp test/TstBodyMover.cpp test/TstGuards.cpp)
target_link_libraries(conventions_test PRIVATE conventions_core doctest::doctest)
target_compile_definitions(conventions_test PRIVATE STYLE="${CMAKE_CURRENT_SOURCE_DIR}/../../.clang-format")
add_test(NAME conventions_test COMMAND conventions_test)
