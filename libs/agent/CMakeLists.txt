updraft_add_library(agent
  SOURCES include/updraft/agent/AgentConfig.h include/updraft/agent/AgentEngine.h include/updraft/agent/AgentService.h
          src/AgentConfig.cpp src/AgentEngine.cpp src/EngineJob.h src/WorkControl.cpp src/AgentService.cpp src/ReportOutbox.cpp src/ReportFacts.cpp src/PackageCache.cpp include/updraft/agent/HoldRule.h include/updraft/agent/PackageCache.h include/updraft/agent/ReportFacts.h include/updraft/agent/ReportOutbox.h src/ServiceUnit.cpp src/Schedule.cpp src/StatePrep.cpp src/TelemetryCollector.cpp src/CommandExecutor.cpp src/ScriptRunner.cpp src/InstallLogStream.cpp src/FileFetcher.cpp src/FetchQueue.cpp include/updraft/agent/FetchQueue.h src/BootDisk.cpp include/updraft/agent/BootDisk.h src/GuestProbe.cpp include/updraft/agent/GuestProbe.h src/PackageManager.cpp include/updraft/agent/PackageManager.h src/PackageJob.cpp include/updraft/agent/PackageJob.h src/PackageRunner.cpp src/Reboot.cpp include/updraft/agent/Reboot.h src/RestartKeeper.cpp include/updraft/agent/RestartKeeper.h src/RestartEndpoint.cpp include/updraft/agent/RestartEndpoint.h include/updraft/agent/PackageRunner.h src/PackageProducts.cpp include/updraft/agent/PackageProducts.h src/VmHost.cpp include/updraft/agent/VmHost.h src/VmRunner.cpp include/updraft/agent/VmRunner.h src/NetbootConfig.cpp include/updraft/agent/NetbootConfig.h src/BootFiles.cpp include/updraft/agent/BootFiles.h src/BootServer.cpp src/HelperLink.cpp include/updraft/agent/HelperLink.h include/updraft/agent/BootServer.h include/updraft/agent/FileFetcher.h include/updraft/agent/InstallLogStream.h include/updraft/agent/ScriptRunner.h src/SelfUpdate.cpp src/StoredValues.cpp include/updraft/agent/StoredValues.h src/PendingRelease.cpp include/updraft/agent/PendingRelease.h src/InstallLogs.cpp include/updraft/agent/SelfUpdate.h include/updraft/agent/InstallLogs.h src/ExternalInstaller.cpp include/updraft/agent/ExternalInstaller.h include/updraft/agent/CommandExecutor.h include/updraft/agent/TelemetryCollector.h include/updraft/agent/StatePrep.h include/updraft/agent/Schedule.h include/updraft/agent/ServiceUnit.h
          src/PostureParser.cpp include/updraft/agent/PostureParser.h src/BlockDevices.cpp include/updraft/agent/BlockDevices.h src/PostureCollector.cpp include/updraft/agent/PostureCollector.h src/PostureWindows.cpp include/updraft/agent/PostureRunner.h include/updraft/agent/BackgroundFact.h src/Wmi.h src/DiskCollector.cpp src/DiskWindows.cpp include/updraft/agent/DiskCollector.h
          src/AccountSystem.cpp src/LinuxAccounts.cpp src/AccountsWindows.cpp include/updraft/agent/AccountSystem.h src/SudoRules.cpp include/updraft/agent/SudoRules.h src/AccountKeeper.cpp include/updraft/agent/AdminTerms.h src/AdminTerms.cpp src/OwnRights.cpp include/updraft/agent/AccountKeeper.h
          src/VmSnapshots.cpp include/updraft/agent/VmSnapshots.h
          src/Authenticode.h src/Authenticode.cpp src/AppImage.cpp include/updraft/agent/AppImage.h src/OpenPrograms.cpp include/updraft/agent/OpenPrograms.h src/OsUpdates.cpp src/UpdateHolds.cpp src/VmFolder.cpp include/updraft/agent/VmFolder.h src/LibvirtHost.cpp src/LibvirtSnapshots.cpp include/updraft/agent/LibvirtHost.h src/HyperVHost.cpp include/updraft/agent/HyperVHost.h
          src/QemuHost.cpp include/updraft/agent/QemuHost.h src/QmpClient.cpp include/updraft/agent/QmpClient.h
          src/TartHost.cpp include/updraft/agent/TartHost.h src/VirtualBoxHost.cpp include/updraft/agent/VirtualBoxHost.h
          src/ProxmoxApi.cpp include/updraft/agent/ProxmoxApi.h src/ProxmoxHost.cpp include/updraft/agent/ProxmoxHost.h
          src/ProxmoxSetup.cpp include/updraft/agent/ProxmoxSetup.h
          src/BundleRunner.cpp include/updraft/agent/BundleRunner.h
          src/ScriptSecrecy.cpp include/updraft/agent/ScriptSecrecy.h
          src/NearbyConfig.cpp include/updraft/agent/NearbyConfig.h src/NearbyServer.cpp include/updraft/agent/NearbyServer.h
          src/NearbyPass.cpp include/updraft/agent/NearbyPass.h src/NearbyFetch.cpp include/updraft/agent/NearbyFetch.h
          src/WakeSender.cpp src/NetworkCards.cpp include/updraft/agent/WakeSender.h
          src/DiskImage.cpp include/updraft/agent/DiskImage.h src/MachineCopy.cpp include/updraft/agent/MachineCopy.h src/MachineIdentity.cpp include/updraft/agent/MachineIdentity.h src/Joining.cpp include/updraft/agent/Joining.h src/CentralSettings.cpp include/updraft/agent/CentralSettings.h src/SettingValues.cpp include/updraft/agent/SettingValues.h src/SettingChoices.cpp include/updraft/agent/SettingChoices.h
          src/OwnFile.cpp include/updraft/agent/OwnFile.h src/SettingsEndpoint.cpp include/updraft/agent/SettingsEndpoint.h src/Enrolment.cpp include/updraft/agent/Enrolment.h
          src/Catalogue.cpp include/updraft/agent/Catalogue.h src/Chosen.cpp include/updraft/agent/Chosen.h src/Removal.cpp include/updraft/agent/Removal.h
          src/SoftwareIcons.cpp include/updraft/agent/SoftwareIcons.h src/Software.cpp src/PortalEndpoint.cpp include/updraft/agent/PortalEndpoint.h src/SelfService.cpp src/HelpKeeper.cpp include/updraft/agent/HelpKeeper.h include/updraft/agent/SelfService.h
          src/TaskRunner.cpp include/updraft/agent/TaskRunner.h src/MessageKeeper.cpp include/updraft/agent/MessageKeeper.h src/MessageEndpoint.cpp include/updraft/agent/MessageEndpoint.h
          src/ComputerProbe.cpp include/updraft/agent/ComputerProbe.h
          src/OwnUpdate.cpp include/updraft/agent/OwnUpdate.h src/OwnParts.cpp include/updraft/agent/OwnParts.h
          src/WakeLine.cpp include/updraft/agent/WakeLine.h
          src/TrustKeeper.cpp include/updraft/agent/TrustKeeper.h src/CommandIntake.cpp include/updraft/agent/CommandIntake.h
          src/DeskBroker.cpp include/updraft/agent/DeskBroker.h src/DeskEndpoint.cpp include/updraft/agent/DeskEndpoint.h src/SessionApp.cpp include/updraft/agent/SessionApp.h src/SessionHelper.cpp include/updraft/agent/SessionHelper.h
          src/TerminalBroker.cpp include/updraft/agent/TerminalBroker.h src/SessionEnding.cpp include/updraft/agent/SessionEnding.h
          src/ManageBroker.cpp include/updraft/agent/ManageBroker.h src/ManagedSystem.cpp include/updraft/agent/ManagedSystem.h
          src/SystemHost.cpp include/updraft/agent/SystemHost.h src/HostFirewall.cpp include/updraft/agent/HostFirewall.h src/ValueParts.cpp include/updraft/agent/ValueParts.h src/SystemWindows.cpp
          src/SystemRecordFile.cpp include/updraft/agent/SystemRecordFile.h src/SystemParts.cpp include/updraft/agent/SystemParts.h src/SystemRunner.cpp include/updraft/agent/SystemRunner.h
          src/SystemdMachine.cpp include/updraft/agent/SystemdMachine.h src/LaunchdMachine.cpp include/updraft/agent/LaunchdMachine.h src/WindowsMachine.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::sealed Updraft::model Updraft::state Updraft::github Updraft::transfer Updraft::uds_runtime
              Updraft::uds_persist Updraft::setup Updraft::swap Updraft::ipc Updraft::boot_net Updraft::io Updraft::httpserver Updraft::live Updraft::terminal Updraft::manage Updraft::mac_apps Updraft::settings
  PRIVATE_LIBS Updraft::certs Updraft::io_curl Updraft::pugixml Updraft::bundle Updraft::sealed_script)
target_compile_definitions(updraft_agent PRIVATE UPDRAFT_VERSION="${PROJECT_VERSION}")
if(WIN32)
  target_link_libraries(updraft_agent PRIVATE ole32 oleaut32 wbemuuid advapi32 wintrust crypt32 iphlpapi ws2_32 wtsapi32 userenv netapi32 wevtapi psapi)   # PostureWindows.cpp: COM, WMI, the registry; Authenticode.cpp
elseif(APPLE)
  target_link_libraries(updraft_agent PRIVATE "-framework IOKit" "-framework CoreFoundation" "-framework SystemConfiguration")   # NetworkCards.cpp, ComputerProbe.cpp
endif()
