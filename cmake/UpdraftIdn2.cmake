# Provides the imported target Updraft::idn2 (IDNA 2008 host names, libidn2). Homebrew and vcpkg both ship pkg-config files.
# Not for Windows, whose programs have every library linked in: libidn2 is under the LGPL, and Windows has ICU for the same.
if(TARGET Updraft::idn2)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(IDN2 REQUIRED IMPORTED_TARGET libidn2)
updraft_dependency(Updraft::idn2 PkgConfig::IDN2)
