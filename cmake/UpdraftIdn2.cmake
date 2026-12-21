# Provides the imported target Updraft::idn2 (IDNA 2008 host names, libidn2). Homebrew and vcpkg both ship pkg-config files.
if(TARGET Updraft::idn2)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(IDN2 REQUIRED IMPORTED_TARGET libidn2)
if(VCPKG_TARGET_TRIPLET MATCHES "static")
  # a static libidn2 needs what its .pc lists privately (libunistring, iconv), and IDN2_STATIC keeps its header from
  # declaring the functions dllimport
  add_library(updraft_idn2_static INTERFACE)
  target_include_directories(updraft_idn2_static INTERFACE ${IDN2_STATIC_INCLUDE_DIRS})
  target_link_directories(updraft_idn2_static INTERFACE ${IDN2_STATIC_LIBRARY_DIRS})
  target_link_libraries(updraft_idn2_static INTERFACE ${IDN2_STATIC_LIBRARIES})
  target_compile_definitions(updraft_idn2_static INTERFACE IDN2_STATIC)
  updraft_dependency(Updraft::idn2 updraft_idn2_static)
else()
  updraft_dependency(Updraft::idn2 PkgConfig::IDN2)
endif()
