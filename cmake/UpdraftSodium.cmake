# Provides the imported target Updraft::sodium.
# vcpkg exposes libsodium as unofficial-sodium; Homebrew / distro packages via pkg-config.
if(TARGET Updraft::sodium)
  return()
endif()

find_package(unofficial-sodium CONFIG QUIET)
if(unofficial-sodium_FOUND)
  add_library(Updraft::sodium ALIAS unofficial-sodium::sodium)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
add_library(Updraft::sodium ALIAS PkgConfig::SODIUM)
