# Signed document models (manifest, policy, schedules): standard C++20 only.
updraft_add_library(model
  SOURCES src/Manifest.cpp src/Policy.cpp src/InstallSchedule.cpp src/InstallGate.cpp src/SignedDocument.cpp src/KeyChain.cpp src/TrustedKeys.cpp src/Rollout.cpp
  PUBLIC_LIBS Updraft::base)
