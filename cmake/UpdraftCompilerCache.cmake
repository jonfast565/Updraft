# ccache, where it is installed: a fresh build folder, such as the one of another worktree, takes what was compiled before.
# Paths below the source folder count as relative, so that worktrees share their results. UPDRAFT_COMPILER_CACHE=OFF does without.
option(UPDRAFT_COMPILER_CACHE "Compile through ccache where it is installed" ON)
if(NOT UPDRAFT_COMPILER_CACHE OR MSVC OR CMAKE_CXX_COMPILER_LAUNCHER)
  return()
endif()
find_program(UPDRAFT_CCACHE ccache)
if(NOT UPDRAFT_CCACHE)
  return()
endif()
set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND}" -E env "CCACHE_BASEDIR=${CMAKE_SOURCE_DIR}" CCACHE_NOHASHDIR=1 "${UPDRAFT_CCACHE}")
set(CMAKE_OBJCXX_COMPILER_LAUNCHER ${CMAKE_CXX_COMPILER_LAUNCHER})
