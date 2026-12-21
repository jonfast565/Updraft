# Provides the imported target Updraft::sodium.
# vcpkg exposes libsodium as unofficial-sodium; Homebrew / distro packages via pkg-config.
if(TARGET Updraft::sodium)
  return()
endif()

find_package(unofficial-sodium CONFIG QUIET)
if(unofficial-sodium_FOUND)
  updraft_dependency(Updraft::sodium unofficial-sodium::sodium)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
updraft_dependency(Updraft::sodium PkgConfig::SODIUM)
