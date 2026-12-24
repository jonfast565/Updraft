# Provides the imported target Updraft::zlib: vcpkg's, or the system's own.
if(TARGET Updraft::zlib)
  return()
endif()
find_package(ZLIB REQUIRED)
updraft_dependency(Updraft::zlib ZLIB::ZLIB)
