# Provides the imported target Updraft::utf8proc (Unicode case mapping). vcpkg and Homebrew both export
# utf8proc::utf8proc; Homebrew ships it as a shared library only, like libsodium and libzstd.
if(TARGET Updraft::utf8proc)
  return()
endif()

find_package(utf8proc CONFIG REQUIRED)
add_library(Updraft::utf8proc ALIAS utf8proc::utf8proc)
