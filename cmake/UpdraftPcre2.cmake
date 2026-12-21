# Provides the imported target Updraft::pcre2 (the 8-bit library).
# vcpkg (usage file of the pcre2 port): find_package(PCRE2 CONFIG COMPONENTS 8BIT) -> PCRE2::8BIT. Fallback: pkg-config.
if(TARGET Updraft::pcre2)
  return()
endif()

find_package(PCRE2 CONFIG QUIET COMPONENTS 8BIT)
if(PCRE2_FOUND AND TARGET PCRE2::8BIT)
  updraft_dependency(Updraft::pcre2 PCRE2::8BIT)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(PCRE2_8 REQUIRED IMPORTED_TARGET libpcre2-8)
updraft_dependency(Updraft::pcre2 PkgConfig::PCRE2_8)
