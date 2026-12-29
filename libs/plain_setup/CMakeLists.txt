# The core of the setup program for plain installers (apps/updraft-plain-setup) and the format of what it carries. That
# program is built for Windows 95, too: standard C++ without std::filesystem.
updraft_add_library(plain_setup
  SOURCES include/updraft/plain_setup/SetupList.h src/SetupList.cpp include/updraft/plain_setup/SetupPayload.h src/SetupPayload.cpp
          include/updraft/plain_setup/SetupSource.h include/updraft/plain_setup/SetupDisk.h src/SetupDisk.cpp include/updraft/plain_setup/SetupGround.h
          include/updraft/plain_setup/FolderSwap.h src/FolderSwap.cpp include/updraft/plain_setup/SetupRun.h src/SetupRun.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::package)
