# The small client for old systems (Windows 3.1 to 8.1, System 6 to Mac OS 9, Mac OS X on PowerPC and Intel): docs/old-systems.md. Standard C++20
# without threads, std::filesystem or sockets, so the old systems' cross-compilers can build it. It speaks HTTP and gopher over whatever connection a system's own part
# makes (Host::connect). Those parts are in apps/updraft9x, apps/updraft-macos9 and apps/updraft-macosx.
updraft_add_library(lite
  SOURCES src/Paths.cpp include/updraft/lite/Paths.h src/Address.cpp include/updraft/lite/Address.h
          src/Proxy.cpp include/updraft/lite/Proxy.h src/RandomPool.cpp include/updraft/lite/RandomPool.h src/Download.cpp include/updraft/lite/Download.h src/Files.cpp include/updraft/lite/Files.h
          src/Config.cpp include/updraft/lite/Config.h src/State.cpp include/updraft/lite/State.h
          src/Commands.cpp include/updraft/lite/Commands.h src/Collector.cpp include/updraft/lite/Collector.h
          src/Desk.cpp include/updraft/lite/Desk.h src/DeskLink.cpp include/updraft/lite/DeskLink.h src/DeskSession.cpp include/updraft/lite/DeskSession.h
          include/updraft/lite/Screen.h src/ScreenTiles.cpp include/updraft/lite/ScreenTiles.h src/WholeClicks.cpp include/updraft/lite/WholeClicks.h
          src/Membership.cpp include/updraft/lite/Membership.h src/CentralSettings.cpp include/updraft/lite/CentralSettings.h
          src/Release.cpp include/updraft/lite/Release.h src/Catalogue.cpp include/updraft/lite/Catalogue.h src/Engine.cpp src/EngineSoftware.cpp src/SoftwareIcons.cpp include/updraft/lite/SoftwareIcons.h include/updraft/lite/Engine.h
          src/Computer.cpp include/updraft/lite/Computer.h include/updraft/lite/Setup.h src/setup/Setup.cpp src/setup/Ground.cpp src/setup/Ground.h
          src/setup/Journal.cpp src/setup/Journal.h src/setup/PackageFile.cpp src/setup/PackageFile.h src/setup/Script.cpp src/setup/Script.h
          src/setup/ScriptFiles.cpp src/setup/ScriptSystem.cpp src/setup/ScriptRemoval.cpp
          src/Charset.cpp include/updraft/lite/Charset.h src/View.cpp include/updraft/lite/View.h src/Shelf.cpp include/updraft/lite/Shelf.h
          src/Progress.cpp include/updraft/lite/Progress.h
          src/Programs.cpp include/updraft/lite/Programs.h src/SelfService.cpp
          src/Contents.cpp include/updraft/lite/Contents.h
          src/MacBinary.cpp include/updraft/lite/MacBinary.h
          src/Payload.cpp include/updraft/lite/Payload.h
          src/StuffIt.cpp include/updraft/lite/StuffIt.h src/stuffit/Archive.cpp src/stuffit/Archive.h src/stuffit/Fork.cpp src/stuffit/Fork.h
          src/stuffit/PrefixCode.cpp src/stuffit/PrefixCode.h src/stuffit/Methods.h src/stuffit/OldMethods.cpp src/stuffit/Method13.cpp
          src/stuffit/Method13Tables.h src/stuffit/Arsenic.cpp
          src/Cli.cpp include/updraft/lite/Cli.h src/Host.cpp include/updraft/lite/Host.h
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::fleet Updraft::bundle Updraft::desk Updraft::sealed
  PRIVATE_LIBS Updraft::live Updraft::sodium Updraft::uds_lang Updraft::uds_runtime Updraft::package)
