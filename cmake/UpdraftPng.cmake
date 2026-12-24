# Provides the imported target Updraft::png (libpng): vcpkg's, Homebrew's or the system's own.
if(TARGET Updraft::png)
  return()
endif()
find_package(PNG REQUIRED)
updraft_dependency(Updraft::png PNG::PNG)
