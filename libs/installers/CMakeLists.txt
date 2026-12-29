# Native installers from plain files, without Updraft on the computer they are for and without an .upkg: what every kind needs to know
# (Layout) and a writer for each. The packager and `updraftctl` use them.
updraft_add_library(installers
  SOURCES include/updraft/installers/DebWriter.h src/DebWriter.cpp include/updraft/installers/Job.h include/updraft/installers/Layout.h
          include/updraft/installers/LinuxContents.h include/updraft/installers/LinuxLayout.h src/LinuxLayout.cpp include/updraft/installers/LinuxNames.h src/LinuxNames.cpp
          include/updraft/installers/PackedFile.h src/PackedFile.cpp include/updraft/installers/RpmWriter.h src/RpmWriter.cpp
          include/updraft/installers/FilesImage.h src/FilesImage.cpp include/updraft/installers/MacInstaller.h src/MacInstaller.cpp src/MacStage.h src/MacStage.cpp
          include/updraft/installers/SetupWriter.h src/SetupWriter.cpp src/SetupProgram.h include/updraft/installers/OwnSetup.h src/OwnSetup.cpp src/SetupFile.h src/SetupFile.cpp src/SetupBrand.h src/SetupBrand.cpp include/updraft/installers/MsiWriter.h src/MsiWriter.cpp src/MsiFile.h src/MsiFile.cpp src/MsiScript.h src/MsiScript.cpp src/MsiTexts.h src/MsiTexts.cpp
          src/WindowsNames.h src/WindowsNames.cpp src/PackedStream.h src/PackedStream.cpp src/TarPacker.h src/TarPacker.cpp src/RpmFiles.h src/RpmFiles.cpp src/RpmHeader.h src/RpmHeader.cpp src/RpmType.h
  PUBLIC_LIBS Updraft::base Updraft::plain_setup
  PRIVATE_LIBS Updraft::pictures Updraft::mac_apps Updraft::package)

# What an .exe begins with. It needs the compiler for old Windows, so it is built before and apart, and every build carries it:
#   cmake --build build/win9x --target plain-setup    (apps/updraft9x)
include("${CMAKE_SOURCE_DIR}/cmake/EmbedFile.cmake")
set(UPDRAFT_PLAIN_SETUP "${CMAKE_SOURCE_DIR}/build/win9x/plain-setup.exe" CACHE FILEPATH "plain-setup.exe of apps/updraft9x; without it the packager makes no .exe")
updraft_embed_file("${CMAKE_CURRENT_BINARY_DIR}/PlainSetupBytes.cpp" "${UPDRAFT_PLAIN_SETUP}" updraftPlainSetup)
target_sources(updraft_installers PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/PlainSetupBytes.cpp")
option(UPDRAFT_NEEDS_PLAIN_SETUP "Stop when that program is missing; tools/release sets it")
if(NOT EXISTS "${UPDRAFT_PLAIN_SETUP}" AND UPDRAFT_NEEDS_PLAIN_SETUP)
  message(FATAL_ERROR "There is no ${UPDRAFT_PLAIN_SETUP}")
elseif(NOT EXISTS "${UPDRAFT_PLAIN_SETUP}")
  message(STATUS "The packager can't make an .exe: there is no ${UPDRAFT_PLAIN_SETUP}")
endif()
