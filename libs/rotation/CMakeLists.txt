# Replacing the publisher's signing key, step by step, while the machines catch up. Standard C++20 only.
updraft_add_library(rotation
  SOURCES include/updraft/rotation/RotationRecord.h include/updraft/rotation/Readiness.h include/updraft/rotation/ReleaseList.h include/updraft/rotation/KeyRotation.h
          src/RotationRecord.cpp src/Readiness.cpp src/ReleaseList.cpp src/KeyRotation.cpp
  PUBLIC_LIBS Updraft::base Updraft::keys Updraft::model Updraft::publish
  PRIVATE_LIBS Updraft::fleet Updraft::github Updraft::rollout)
