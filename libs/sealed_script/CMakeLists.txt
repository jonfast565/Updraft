# Scripts and their output that the fleet server passes on but cannot read: the machines' keys, sealing and opening. Shared by the
# agent, the console and updraftctl. Standard C++20 only.
updraft_add_library(sealed_script
  SOURCES include/updraft/sealed_script/MachineCard.h include/updraft/sealed_script/KnownMachines.h include/updraft/sealed_script/ScriptSealer.h
          include/updraft/sealed_script/SealedOutput.h include/updraft/sealed_script/PageReader.h
          src/MachineCard.cpp src/KnownMachines.cpp src/ScriptSealer.cpp src/SealedOutput.cpp src/PageReader.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::sealed)
