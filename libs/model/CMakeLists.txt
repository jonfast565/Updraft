# Signed document models (manifest, policy, schedules): standard C++20 only.
updraft_add_library(model
  SOURCES src/Manifest.cpp src/Policy.cpp src/InstallSchedule.cpp src/Rollout.cpp src/Signatures.cpp src/SignerLabel.cpp src/TrustFile.cpp src/RootChain.cpp src/Trust.cpp src/AcceptedSerials.cpp src/EnrolCode.cpp src/MachineKey.cpp src/SealedPost.cpp include/updraft/model/SealedPost.h src/SettingsSchema.cpp src/MachineSettings.cpp
  PUBLIC_LIBS Updraft::base)
