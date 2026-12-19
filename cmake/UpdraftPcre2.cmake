# Provides the imported target Updraft::pcre2 (the 8-bit library).
# vcpkg (usage file of the pcre2 port): find_package(PCRE2 CONFIG COMPONENTS 8BIT) -> PCRE2::8BIT. Fallback: pkg-config.
if(TARGET Updraft::pcre2)
  return()
endif()

find_package(PCRE2 CONFIG QUIET COMPONENTS 8BIT)
if(PCRE2_FOUND AND TARGET PCRE2::8BIT)
  add_library(Updraft::pcre2 ALIAS PCRE2::8BIT)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(PCRE2_8 REQUIRED IMPORTED_TARGET libpcre2-8)
add_library(Updraft::pcre2 ALIAS PkgConfig::PCRE2_8)
