# Provides the imported targets Updraft::opus, Updraft::speexdsp and, where it knows the system, Updraft::miniaudio.
# Opus and SpeexDSP come with pkg-config files everywhere (vcpkg's Opus has a package for CMake as well); miniaudio is one header.
if(TARGET Updraft::opus)
  return()
endif()

find_package(Opus CONFIG QUIET)
if(TARGET Opus::opus)
  updraft_dependency(Updraft::opus Opus::opus)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
  updraft_dependency(Updraft::opus PkgConfig::OPUS)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SPEEXDSP REQUIRED IMPORTED_TARGET speexdsp)
updraft_dependency(Updraft::speexdsp PkgConfig::SPEEXDSP)

if(NOT HAIKU)
  find_path(MINIAUDIO_INCLUDE miniaudio.h PATH_SUFFIXES miniaudio REQUIRED)
  add_library(Updraft::miniaudio INTERFACE IMPORTED GLOBAL)
  target_include_directories(Updraft::miniaudio INTERFACE "${MINIAUDIO_INCLUDE}")
endif()
