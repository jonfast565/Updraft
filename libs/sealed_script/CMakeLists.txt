# Scripts and their output that the fleet server passes on but cannot read: who can be sent one, sealing and opening. Shared by the
# agent, the console and updraftctl. Standard C++20 only.
updraft_add_library(sealed_script
  SOURCES include/updraft/sealed_script/ScriptSealer.h include/updraft/sealed_script/Recipients.h include/updraft/sealed_script/PageReader.h
          src/ScriptSealer.cpp src/Recipients.cpp src/PageReader.cpp
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::fleet Updraft::certs)
