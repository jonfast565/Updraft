# Signed document models (manifest, policy, schedules): standard C++20 only.
updraft_add_library(model
  SOURCES src/Manifest.cpp src/Policy.cpp src/InstallSchedule.cpp src/SignedDocument.cpp src/KeyChain.cpp src/TrustedKeys.cpp src/Rollout.cpp src/Signatures.cpp src/SignerLabel.cpp src/TrustFile.cpp src/Trust.cpp src/AcceptedSerials.cpp
  PUBLIC_LIBS Updraft::base)
