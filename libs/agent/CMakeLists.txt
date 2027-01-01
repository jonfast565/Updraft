# How a machine is restarted: a class for each system, built where it belongs (src/restart/RestartTool.h).
if(WIN32)
  set(_restart src/restart/WindowsRestart.cpp)
else()
  set(_restart src/restart/LinuxRestart.cpp)
endif()
updraft_add_library(agent
  SOURCES ${_restart} src/restart/RestartTool.cpp
          include/updraft/agent/AgentEngine.h include/updraft/agent/AgentIo.h include/updraft/agent/AgentService.h include/updraft/agent/ServiceIo.h
 src/AgentEngine.cpp src/Rounds.cpp src/JobAftermath.cpp include/updraft/agent/ReleaseDesk.h include/updraft/agent/ReleaseHost.h src/ReleaseDesk.cpp src/ReleaseSide.h include/updraft/agent/AgentAnswers.h src/AgentAnswers.cpp include/updraft/agent/PolicyDesk.h include/updraft/agent/PolicyHost.h src/PolicyDesk.cpp src/PolicySide.h  src/InstallSide.h
 include/updraft/agent/Restarter.h include/updraft/agent/MachineAccess.h src/fleet/FleetLink.cpp src/fleet/ServerFinder.cpp src/fleet/NetworkWatch.cpp src/FleetByCode.cpp include/updraft/agent/FleetByCode.h src/fleet/FleetSide.cpp src/fleet/CommandResults.cpp src/fleet/CommandInbox.cpp src/fleet/SystemDesk.cpp src/fleet/SettingsRounds.cpp src/fleet/MachineState.cpp src/InstallGrants.cpp src/InstallOrders.cpp src/AttendedInstall.cpp src/start/StartRepair.cpp src/start/StateOpening.cpp src/start/PartStarter.cpp src/start/TelemetryStart.cpp src/start/VmStart.cpp src/start/NetbootStart.cpp src/start/PackageStart.cpp src/start/SessionStart.cpp src/start/FetchStart.cpp src/start/FilesStart.cpp src/files/FileLine.cpp src/files/QueueReports.cpp src/commands/FileJobCommand.cpp src/start/BundleStart.cpp src/start/RestartStart.cpp src/start/TaskStart.cpp src/start/MessageStart.cpp src/start/ScriptStart.cpp src/start/ReportStart.cpp src/start/AccountStart.cpp src/start/SelfServiceStart.cpp src/fleet/NearbyDesk.cpp
 src/CommandDesk.cpp include/updraft/agent/CommandDesk.h include/updraft/agent/CommandHandler.h include/updraft/agent/CommandHost.h include/updraft/agent/CommandOrder.h include/updraft/agent/CommandResult.h include/updraft/agent/BackgroundCommand.h src/BackgroundCommand.cpp include/updraft/agent/GeneralCommands.h src/GeneralCommands.cpp include/updraft/agent/InstallCommands.h src/InstallCommands.cpp include/updraft/agent/JobCommand.h src/JobCommand.cpp include/updraft/agent/SessionCommands.h src/SessionCommands.cpp
 src/commands/AccountCommand.cpp src/commands/CollectCommand.cpp src/commands/CommandTable.cpp src/commands/FetchCommand.cpp src/commands/MessageCommand.cpp src/commands/NetbootCommand.cpp src/commands/PackagesCommand.cpp src/commands/RestartCommand.cpp src/commands/ScriptCommand.cpp src/commands/VmCommand.cpp src/commands/WakeCommand.cpp
 src/WorkControl.cpp include/updraft/agent/WorkControl.h include/updraft/agent/WorkRef.h include/updraft/agent/Work.h src/Work.cpp include/updraft/agent/Voice.h src/Voice.cpp
 src/work/CollectWork.cpp src/work/FetchWork.cpp src/work/FilesWork.cpp src/work/InstallJobWork.cpp src/work/PackagesWork.cpp src/work/QueuedFetchWork.cpp src/work/QueuedInstallWork.cpp src/work/QueuedPackagesWork.cpp src/work/RestartWork.cpp src/work/ScriptWork.cpp src/work/TaskWork.cpp src/work/VmWork.cpp src/work/WorkTable.cpp src/AgentService.cpp src/ReportOutbox.cpp src/ReportFacts.cpp include/updraft/agent/ReportFacts.h include/updraft/agent/ReportOutbox.h src/StatePrep.cpp  src/FileFetcher.cpp src/FetchQueue.cpp src/FetchDesk.cpp include/updraft/agent/FetchDesk.h src/ScriptThread.cpp include/updraft/agent/ScriptThread.h src/QueuedReader.cpp include/updraft/agent/FetchQueue.h include/updraft/agent/QueuedFetch.h src/Reboot.cpp include/updraft/agent/Reboot.h src/RestartKeeper.cpp include/updraft/agent/RestartKeeper.h src/RestartEndpoint.cpp include/updraft/agent/RestartEndpoint.h include/updraft/agent/FileFetcher.h   include/updraft/agent/StatePrep.h
 src/OwnRights.cpp
         
         
         
         
          src/BundleRunner.cpp include/updraft/agent/BundleRunner.h
 src/NearbyServer.cpp include/updraft/agent/NearbyServer.h
          src/NearbyPass.cpp include/updraft/agent/NearbyPass.h
          src/Broadcaster.cpp src/WakeSender.cpp include/updraft/agent/WakeSender.h
          src/MachineCopy.cpp include/updraft/agent/MachineCopy.h src/Joining.cpp include/updraft/agent/Joining.h src/CentralSettings.cpp include/updraft/agent/CentralSettings.h src/SettingValues.cpp include/updraft/agent/SettingValues.h src/SettingChoices.cpp include/updraft/agent/SettingChoices.h
          src/OwnFile.cpp include/updraft/agent/OwnFile.h src/SettingsEndpoint.cpp include/updraft/agent/SettingsEndpoint.h src/Enrollment.cpp include/updraft/agent/Enrollment.h
          src/Catalogue.cpp include/updraft/agent/Catalogue.h src/Chosen.cpp include/updraft/agent/Chosen.h
          src/SoftwareIcons.cpp include/updraft/agent/SoftwareIcons.h src/software/SoftwareDesk.cpp include/updraft/agent/SoftwareDesk.h src/software/ProductList.cpp src/software/OwnWindow.cpp src/software/SoftwareChoices.cpp src/software/SystemSoftware.cpp src/software/SoftwareOffers.cpp include/updraft/agent/SoftwareOffers.h src/software/SoftwarePortal.cpp include/updraft/agent/SoftwarePortal.h src/software/AssignedKeeper.cpp src/PortalEndpoint.cpp include/updraft/agent/PortalEndpoint.h src/SelfService.cpp src/HelpKeeper.cpp include/updraft/agent/HelpKeeper.h include/updraft/agent/SelfService.h
          src/TaskRunner.cpp include/updraft/agent/TaskRunner.h src/MessageKeeper.cpp include/updraft/agent/MessageKeeper.h src/MessageEndpoint.cpp include/updraft/agent/MessageEndpoint.h
          src/ConsoleNeeds.cpp include/updraft/agent/ConsoleNeeds.h src/HomeUpdates.cpp include/updraft/agent/HomeUpdates.h src/OwnSetup.cpp include/updraft/agent/OwnSetup.h
          src/TrustKeeper.cpp include/updraft/agent/TrustKeeper.h src/CommandIntake.cpp include/updraft/agent/CommandIntake.h
 src/DeskEndpoint.cpp include/updraft/agent/DeskEndpoint.h
 src/SystemLimits.cpp src/MachineReports.cpp include/updraft/agent/MachineReports.h src/SystemRunner.cpp include/updraft/agent/SystemRunner.h
  PUBLIC_LIBS Updraft::discover Updraft::discover_net Updraft::agent_sessions Updraft::agent_work Updraft::agent_install Updraft::agent_run Updraft::machine_care Updraft::machine_facts Updraft::agent_config Updraft::fleet Updraft::os_packages Updraft::vm_hosts Updraft::sealed Updraft::model Updraft::state Updraft::github Updraft::transfer Updraft::uds_runtime
              Updraft::uds_persist Updraft::setup Updraft::swap Updraft::ipc Updraft::boot_net Updraft::io Updraft::httpserver Updraft::live Updraft::terminal Updraft::manage Updraft::mac_apps Updraft::settings
  PRIVATE_LIBS Updraft::certs Updraft::bundle)
set_source_files_properties(src/ConsoleNeeds.cpp PROPERTIES COMPILE_DEFINITIONS "UPDRAFT_NEEDS_MACOS=\"${UPDRAFT_NEEDS_MACOS}\";UPDRAFT_NEEDS_GLIBC=\"${UPDRAFT_NEEDS_GLIBC}\"")
if(WIN32)
  target_link_libraries(updraft_agent PRIVATE advapi32 ws2_32 wtsapi32)
endif()
