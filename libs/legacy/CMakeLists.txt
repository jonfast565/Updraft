# The small client for old systems (Windows 3.1 to 8.1, System 6 to Mac OS 9, Mac OS X on PowerPC and Intel): docs/old-systems.md. Standard C++20
# without threads, std::filesystem or sockets, so the old systems' cross-compilers can build it. It speaks HTTP and gopher over whatever connection a system's own part
# makes (Host::connect). Those parts are in apps/updraft9x, apps/updraft-macos9 and apps/updraft-macosx.
include(OldHelp)
updraft_old_help(_help)
updraft_add_library(legacy
  SOURCES "${_help}" src/HelpText.cpp include/updraft/legacy/HelpText.h src/Paths.cpp include/updraft/legacy/Paths.h src/Address.cpp include/updraft/legacy/Address.h
          src/Entry.cpp src/Proxy.cpp src/ProxySettings.cpp include/updraft/legacy/Proxy.h include/updraft/legacy/ProxySettings.h src/RandomPool.cpp include/updraft/legacy/RandomPool.h src/Download.cpp include/updraft/legacy/Download.h src/Blocks.cpp src/Files.cpp include/updraft/legacy/Files.h
          src/Config.cpp src/Reader.cpp include/updraft/legacy/Config.h include/updraft/legacy/Product.h src/Attempt.cpp src/CommandsReader.cpp src/MemberReader.cpp src/MessagesReader.cpp src/ProductReader.cpp src/SelfServiceReader.cpp src/SoftwareReader.cpp src/State.cpp src/StateFile.cpp include/updraft/legacy/Attempt.h include/updraft/legacy/Later.h include/updraft/legacy/ProductState.h include/updraft/legacy/State.h include/updraft/legacy/StateFile.h
          src/Commands.cpp include/updraft/legacy/Commands.h src/Collector.cpp src/StoredZstd.cpp include/updraft/legacy/Collector.h
          src/Desk.cpp include/updraft/legacy/Desk.h src/DeskLink.cpp include/updraft/legacy/DeskLink.h src/DeskSession.cpp include/updraft/legacy/DeskSession.h
          include/updraft/legacy/Screen.h src/ScreenTiles.cpp include/updraft/legacy/ScreenTiles.h src/WholeClicks.cpp include/updraft/legacy/WholeClicks.h
          src/Membership.cpp include/updraft/legacy/Membership.h src/CentralSettings.cpp include/updraft/legacy/CentralSettings.h
          src/Release.cpp include/updraft/legacy/Release.h src/Catalogue.cpp include/updraft/legacy/Catalogue.h src/Arguments.cpp src/Engine.cpp src/FileSettings.cpp src/RegistrySettings.cpp src/ServiceSettings.cpp src/SystemSettings.cpp src/Ace.cpp src/NtRights.cpp include/updraft/legacy/NtRights.h include/updraft/legacy/FileSettings.h include/updraft/legacy/RegistrySettings.h include/updraft/legacy/ServiceSettings.h include/updraft/legacy/SystemSettings.h include/updraft/legacy/SystemAccess.h src/SoftwareIcons.cpp include/updraft/legacy/SoftwareIcons.h include/updraft/legacy/Engine.h include/updraft/legacy/ProductStatus.h include/updraft/legacy/SoftwareStatus.h
          src/RegValue.cpp src/Registry.cpp include/updraft/legacy/Computer.h include/updraft/legacy/RegValue.h include/updraft/legacy/Registry.h include/updraft/legacy/Shortcut.h include/updraft/legacy/Setup.h src/setup/InstallLog.cpp src/setup/Leftovers.cpp src/setup/Setup.cpp src/setup/Ground.cpp src/setup/Ground.h src/setup/Trail.cpp include/updraft/legacy/Trail.h
          src/setup/Journal.cpp src/setup/Journal.h src/setup/PackageFile.cpp src/setup/PackageFile.h src/setup/Script.cpp src/setup/Installed.h src/setup/Script.h
          src/setup/ScriptFiles.cpp src/setup/ScriptSystem.cpp src/setup/ScriptRemoval.cpp
 src/IniReader.cpp src/View.cpp include/updraft/legacy/View.h src/Shelf.cpp include/updraft/legacy/Shelf.h
          src/Bars.cpp src/Progress.cpp src/ProgressFile.cpp include/updraft/legacy/Bars.h include/updraft/legacy/Progress.h include/updraft/legacy/ProgressFile.h
          src/Programs.cpp src/Running.cpp include/updraft/legacy/Program.h include/updraft/legacy/Programs.h include/updraft/legacy/Running.h
          src/setup/MsiSteps.cpp include/updraft/legacy/MsiSteps.h src/OwnInstaller.cpp src/OwnInstaller.h src/OwnFile.cpp include/updraft/legacy/OwnFile.h src/SettingsBook.cpp include/updraft/legacy/SettingsBook.h
          src/InstallerBox.cpp include/updraft/legacy/InstallerBox.h src/JoinFile.cpp include/updraft/legacy/JoinFile.h include/updraft/legacy/InstallerSystem.h src/setup/ClientFolder.cpp src/setup/ClientFolder.h src/setup/Installation.cpp include/updraft/legacy/Installation.h src/setup/SetupWork.cpp include/updraft/legacy/SetupWork.h src/setup/Removal.cpp include/updraft/legacy/Removal.h
          src/engine/AboutPage.cpp src/engine/AboutPage.h src/engine/BesideChange.cpp src/engine/BesideChange.h src/engine/Choices.cpp src/engine/Choices.h src/engine/ChosenSoftware.cpp src/engine/ChosenSoftware.h src/engine/ClientEngine.cpp src/engine/ClientEngine.h src/engine/Common.cpp src/engine/Common.h src/engine/Fetcher.cpp src/engine/Fetcher.h src/engine/HelpDesk.cpp src/engine/HelpDesk.h src/engine/InPlaceChange.h src/engine/Installs.cpp src/engine/Installs.h src/engine/MsiChange.cpp src/engine/MsiChange.h src/engine/Offer.h src/engine/OfferFinder.cpp src/engine/OfferFinder.h src/engine/Orders.cpp src/engine/Orders.h src/engine/OwnChange.cpp src/engine/OwnChange.h src/engine/OwnComputer.cpp src/engine/OwnComputer.h src/engine/PolicyCheck.cpp src/engine/PolicyCheck.h src/engine/Record.cpp src/engine/Record.h src/engine/Reports.cpp src/engine/Reports.h src/engine/SoftwareRemoval.cpp src/engine/SoftwareRemoval.h src/engine/StatusWords.cpp src/engine/StatusWords.h src/engine/SystemCare.cpp src/engine/SystemCare.h
          include/updraft/legacy/SignerCheck.h include/updraft/legacy/WebAccess.h
          src/Contents.cpp include/updraft/legacy/Contents.h
          src/MacBinary.cpp include/updraft/legacy/MacBinary.h
          src/RiscOsFileType.cpp include/updraft/legacy/RiscOsFileType.h src/PackManFiles.cpp include/updraft/legacy/PackManFiles.h
          src/Payload.cpp include/updraft/legacy/Payload.h
          src/Cli.cpp include/updraft/legacy/Cli.h src/Host.cpp include/updraft/legacy/Host.h include/updraft/legacy/RunRequest.h include/updraft/legacy/RunResult.h include/updraft/legacy/Step.h
  PUBLIC_LIBS Updraft::stuffit Updraft::base Updraft::model Updraft::settings Updraft::fleet Updraft::bundle Updraft::desk Updraft::sealed
  PRIVATE_LIBS Updraft::live Updraft::sodium Updraft::uds_lang Updraft::uds_runtime Updraft::package)
