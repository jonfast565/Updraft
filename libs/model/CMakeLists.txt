updraft_add_library(model
  SOURCES src/Manifest.cpp src/Policy.cpp src/InstallSchedule.cpp src/SignedDocument.cpp
  PUBLIC_LIBS Updraft::core Qt6::Core)
