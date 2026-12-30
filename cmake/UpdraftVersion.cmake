# The one version of every program and package, the clients for old systems included. docs/versions.md says when it goes up.
set(UPDRAFT_RELEASE 0.38.0)
# Another one is given to build an update of the same sources (docs/self-update.md).
set(UPDRAFT_BUILD_VERSION "" CACHE STRING "A version to build instead of the one in cmake/UpdraftVersion.cmake")
if(UPDRAFT_BUILD_VERSION)
  set(UPDRAFT_RELEASE "${UPDRAFT_BUILD_VERSION}")
endif()
