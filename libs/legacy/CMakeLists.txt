# The small client for old systems (Windows 3.1 to 8.1, System 6 to Mac OS 9, Mac OS X on PowerPC and Intel): docs/old-systems.md. Standard C++20
# without threads, std::filesystem or sockets, so the old systems' cross-compilers can build it. It speaks HTTP and gopher over whatever connection a system's own part
# makes (Host::connect). Those parts are in apps/updraft9x, apps/updraft-macos9 and apps/updraft-macosx.
updraft_add_library(legacy
  SOURCES src/Paths.cpp include/updraft/legacy/Paths.h src/Address.cpp include/updraft/legacy/Address.h
          src/Proxy.cpp include/updraft/legacy/Proxy.h src/RandomPool.cpp include/updraft/legacy/RandomPool.h src/Download.cpp include/updraft/legacy/Download.h src/Files.cpp include/updraft/legacy/Files.h
          src/Config.cpp include/updraft/legacy/Config.h src/State.cpp include/updraft/legacy/State.h
          src/Commands.cpp include/updraft/legacy/Commands.h src/Collector.cpp include/updraft/legacy/Collector.h
          src/Desk.cpp include/updraft/legacy/Desk.h src/DeskLink.cpp include/updraft/legacy/DeskLink.h src/DeskSession.cpp include/updraft/legacy/DeskSession.h
          include/updraft/legacy/Screen.h src/ScreenTiles.cpp include/updraft/legacy/ScreenTiles.h src/WholeClicks.cpp include/updraft/legacy/WholeClicks.h
          src/Membership.cpp include/updraft/legacy/Membership.h src/CentralSettings.cpp include/updraft/legacy/CentralSettings.h
          src/Release.cpp include/updraft/legacy/Release.h src/Catalogue.cpp include/updraft/legacy/Catalogue.h src/Engine.cpp src/EngineSoftware.cpp src/EngineSystem.cpp src/SystemSettings.cpp src/NtRights.cpp include/updraft/legacy/NtRights.h include/updraft/legacy/SystemSettings.h include/updraft/legacy/SystemAccess.h src/SoftwareIcons.cpp include/updraft/legacy/SoftwareIcons.h include/updraft/legacy/Engine.h
          src/Computer.cpp include/updraft/legacy/Computer.h include/updraft/legacy/Setup.h src/setup/Setup.cpp src/setup/Ground.cpp src/setup/Ground.h src/setup/Trail.cpp include/updraft/legacy/Trail.h
          src/setup/Journal.cpp src/setup/Journal.h src/setup/PackageFile.cpp src/setup/PackageFile.h src/setup/Script.cpp src/setup/Script.h
          src/setup/ScriptFiles.cpp src/setup/ScriptSystem.cpp src/setup/ScriptRemoval.cpp
          src/Charset.cpp include/updraft/legacy/Charset.h src/View.cpp include/updraft/legacy/View.h src/Shelf.cpp include/updraft/legacy/Shelf.h
          src/Progress.cpp include/updraft/legacy/Progress.h
          src/Programs.cpp include/updraft/legacy/Programs.h src/SelfService.cpp
          src/OwnFile.cpp include/updraft/legacy/OwnFile.h src/SettingsBook.cpp include/updraft/legacy/SettingsBook.h
          src/Contents.cpp include/updraft/legacy/Contents.h
          src/MacBinary.cpp include/updraft/legacy/MacBinary.h
          src/Payload.cpp include/updraft/legacy/Payload.h
          src/StuffIt.cpp include/updraft/legacy/StuffIt.h src/stuffit/Archive.cpp src/stuffit/Archive.h src/stuffit/Fork.cpp src/stuffit/Fork.h
          src/stuffit/PrefixCode.cpp src/stuffit/PrefixCode.h src/stuffit/Methods.h src/stuffit/OldMethods.cpp src/stuffit/Method13.cpp
          src/stuffit/Method13Tables.h src/stuffit/Arsenic.cpp
          src/Cli.cpp include/updraft/legacy/Cli.h src/Host.cpp include/updraft/legacy/Host.h
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::settings Updraft::fleet Updraft::bundle Updraft::desk Updraft::sealed
  PRIVATE_LIBS Updraft::live Updraft::sodium Updraft::uds_lang Updraft::uds_runtime Updraft::package)
