# Provides the imported target Updraft::zstd.
# vcpkg (usage file of the zstd port): find_package(zstd CONFIG) -> zstd::libzstd
# (some versions only export zstd::libzstd_shared / zstd::libzstd_static). Fallback: pkg-config.
if(TARGET Updraft::zstd)
  return()
endif()

find_package(zstd CONFIG QUIET)
if(zstd_FOUND)
  foreach(_t zstd::libzstd zstd::libzstd_shared zstd::libzstd_static)
    if(TARGET ${_t})
      updraft_dependency(Updraft::zstd ${_t})
      return()
    endif()
  endforeach()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(ZSTD REQUIRED IMPORTED_TARGET libzstd)
updraft_dependency(Updraft::zstd PkgConfig::ZSTD)
