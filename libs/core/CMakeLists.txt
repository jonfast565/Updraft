updraft_add_library(core STATIC_TWIN
  SOURCES src/Version.cpp src/Platform.cpp src/Paths.cpp src/Crypto.cpp src/Rollout.cpp src/Redirect.cpp src/FileModes.cpp src/TrustedPath.cpp include/updraft/core/TrustedPath.h src/Progress.cpp include/updraft/core/Progress.h
  PUBLIC_LIBS Updraft::base Updraft::db Qt6::Core
  PRIVATE_LIBS Updraft::sodium $<$<PLATFORM_ID:Windows>:advapi32>)
