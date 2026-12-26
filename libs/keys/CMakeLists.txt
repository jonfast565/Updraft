# The one home of the approval keys on an operator's computer: the secrets in the system's store, what is public about them
# in a small file. Standard C++20 only.
updraft_add_library(keys
  SOURCES include/updraft/keys/KeyRing.h src/KeyRing.cpp include/updraft/keys/ApprovalKey.h src/ApprovalKey.cpp include/updraft/keys/KeyBackup.h src/KeyBackup.cpp include/updraft/keys/KnownFleet.h src/KnownFleet.cpp include/updraft/keys/MachineDesk.h src/MachineDesk.cpp
  PUBLIC_LIBS Updraft::base Updraft::secret_store Updraft::model Updraft::certs
  PRIVATE_LIBS Updraft::sealed)
