# Turns a file of any kind into something agents install: works out what it is, how it is packaged and what it says about itself.
# The packager app, the fleet console's Packager page and `updraftctl external add` all use this.
updraft_add_library(packager
  SOURCES include/updraft/packager/FileName.h src/FileName.cpp src/Token.cpp include/updraft/packager/Program.h src/Program.cpp include/updraft/packager/Platforms.h src/Platforms.cpp src/Bytes.h src/WindowsResources.h src/WindowsResources.cpp include/updraft/packager/AppPicture.h src/AppPicture.cpp src/WindowsVersion.h src/WindowsVersion.cpp
          include/updraft/packager/InstallerSniffer.h src/InstallerSniffer.cpp include/updraft/packager/Finding.h include/updraft/packager/Recognizer.h src/Recognizer.cpp src/SetupMaker.cpp
          include/updraft/packager/PackageFacts.h src/PackageFacts.cpp src/Archive.h src/Archive.cpp
          include/updraft/packager/Recipe.h src/Recipe.cpp src/InstallScript.h src/InstallScript.cpp src/Payload.h src/Payload.cpp src/FileList.h src/FileList.cpp src/LayoutMaker.h src/LayoutMaker.cpp src/SitMaker.h src/SitMaker.cpp
          include/updraft/packager/Packager.h src/Packager.cpp
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::pictures Updraft::mac_apps Updraft::publish
  PRIVATE_LIBS Updraft::installers Updraft::legacy Updraft::package Updraft::uds_lang)
