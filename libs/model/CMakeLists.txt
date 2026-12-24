# Signed document models (manifest, policy, schedules): standard C++20 only.
updraft_add_library(model STATIC_TWIN
  SOURCES src/Manifest.cpp src/Policy.cpp src/InstallSchedule.cpp src/InstallGate.cpp src/Rollout.cpp src/Signatures.cpp src/SignerLabel.cpp src/TrustFile.cpp src/RootChain.cpp src/Trust.cpp src/AcceptedSerials.cpp src/CarriedProof.cpp include/updraft/model/CarriedProof.h src/EnrolCode.cpp src/MachineKey.cpp src/SealedPost.cpp src/SealedLetter.cpp src/SealedLetterRandom.cpp src/SealedOutput.cpp include/updraft/model/SealedLetter.h include/updraft/model/SealedOutput.h include/updraft/model/SealedPost.h src/SettingsSchema.cpp src/MachineSettings.cpp src/Catalog.cpp src/SoftwareOffer.cpp include/updraft/model/SoftwareOffer.h
  PUBLIC_LIBS Updraft::base)
