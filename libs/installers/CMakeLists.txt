# Native installers from plain files, without Updraft on the computer they are for and without an .upkg: what every kind needs to know
# (Layout) and a writer for each. The packager and `updraftctl` use them.
updraft_add_library(installers
  SOURCES include/updraft/installers/DebWriter.h src/DebWriter.cpp include/updraft/installers/Job.h include/updraft/installers/Layout.h
          include/updraft/installers/LinuxContents.h include/updraft/installers/LinuxLayout.h src/LinuxLayout.cpp include/updraft/installers/LinuxNames.h src/LinuxNames.cpp
          include/updraft/installers/PackedFile.h src/PackedFile.cpp include/updraft/installers/RpmWriter.h src/RpmWriter.cpp
          include/updraft/installers/FilesImage.h src/FilesImage.cpp include/updraft/installers/MacInstaller.h src/MacInstaller.cpp src/MacStage.h src/MacStage.cpp
          include/updraft/installers/SetupWriter.h src/SetupWriter.cpp include/updraft/installers/MsiWriter.h src/MsiWriter.cpp src/MsiFile.h src/MsiFile.cpp src/MsiScript.h src/MsiScript.cpp src/MsiTexts.h src/MsiTexts.cpp
          src/WindowsNames.h src/WindowsNames.cpp src/PackedStream.h src/PackedStream.cpp src/TarPacker.h src/TarPacker.cpp src/RpmFiles.h src/RpmFiles.cpp src/RpmHeader.h src/RpmHeader.cpp src/RpmType.h
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::plain_setup Updraft::mac_apps Updraft::package)
