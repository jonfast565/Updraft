# Provides the imported target Updraft::utf8proc (Unicode case mapping). vcpkg and Homebrew both export
# utf8proc::utf8proc; Homebrew ships it as a shared library only, like libsodium and libzstd. Debian and Fedora ship
# only a pkg-config file.
if(TARGET Updraft::utf8proc)
  return()
endif()

find_package(utf8proc CONFIG QUIET)
if(TARGET utf8proc::utf8proc AND NOT HAIKU)   # HaikuPorts' file names a folder that is not there
  updraft_dependency(Updraft::utf8proc utf8proc::utf8proc)
  return()
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(UTF8PROC REQUIRED IMPORTED_TARGET libutf8proc)
updraft_dependency(Updraft::utf8proc PkgConfig::UTF8PROC)
