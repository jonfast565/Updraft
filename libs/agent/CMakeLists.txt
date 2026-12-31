updraft_add_library(agent
  SOURCES include/updraft/agent/AgentConfig.h include/updraft/agent/ProductConfig.h include/updraft/agent/AgentEngine.h include/updraft/agent/AgentIo.h include/updraft/agent/AgentService.h include/updraft/agent/ServiceIo.h
          src/AgentConfig.cpp src/ConfigReader.cpp src/Value.cpp src/AgentEngine.cpp src/EngineCommands.cpp src/WorkerHost.cpp src/InstallSide.h src/AgentEngine.cpp
          include/updraft/agent/HealthProbe.h
          include/updraft/agent/HeldRelease.h
          include/updraft/agent/InstallDesk.h
          include/updraft/agent/InstallHost.h
          include/updraft/agent/InstallJob.h
          include/updraft/agent/InstallSpec.h
          include/updraft/agent/InstallWork.h include/updraft/agent/VendorWork.h
          include/updraft/agent/InstallWorker.h
          include/updraft/agent/OwnDebs.h
          include/updraft/agent/PackageFetch.h
          include/updraft/agent/ReleaseCheck.h
          include/updraft/agent/VendorInstalls.h
          include/updraft/agent/WorkAnswer.h
          src/HealthProbe.cpp
          src/HeldRelease.cpp
          src/InstallDesk.cpp
          src/InstallWorker.cpp
          src/OwnDebs.cpp
          src/PackageFetch.cpp
          src/ReleaseCheck.cpp
          src/VendorInstalls.cpp src/WorkControl.cpp src/AgentService.cpp src/ReportOutbox.cpp src/ReportFacts.cpp src/PackageCache.cpp include/updraft/agent/HoldRule.h include/updraft/agent/PackageCache.h include/updraft/agent/ReportFacts.h include/updraft/agent/ReportOutbox.h src/ServiceUnit.cpp src/ProxySpec.cpp src/StatePrep.cpp src/TelemetryCollector.cpp src/CommandExecutor.cpp src/OutputChunker.cpp src/ScriptResult.cpp src/ScriptRunner.cpp src/InstallLogStream.cpp src/FileFetcher.cpp src/FetchQueue.cpp src/FetchDesk.cpp include/updraft/agent/FetchDesk.h src/CommandReports.cpp include/updraft/agent/CommandReports.h src/ScriptThread.cpp include/updraft/agent/ScriptThread.h src/VmDesk.cpp include/updraft/agent/VmDesk.h src/NetbootDesk.cpp include/updraft/agent/NetbootDesk.h src/PackageDesk.cpp include/updraft/agent/PackageDesk.h src/LiveSessions.cpp include/updraft/agent/LiveSessions.h src/QueuedReader.cpp include/updraft/agent/FetchQueue.h include/updraft/agent/QueuedFetch.h src/GuestProbe.cpp include/updraft/agent/GuestProbe.h src/PackageJob.cpp include/updraft/agent/PackageJob.h src/ApprovedPackage.cpp include/updraft/agent/ApprovedPackage.h src/PackageRunner.cpp src/BootMark.cpp src/Reboot.cpp include/updraft/agent/BootMark.h include/updraft/agent/Reboot.h src/RestartKeeper.cpp include/updraft/agent/RestartKeeper.h src/RestartEndpoint.cpp include/updraft/agent/RestartEndpoint.h include/updraft/agent/PackageRunner.h src/PackageProducts.cpp include/updraft/agent/PackageProducts.h src/VmRunner.cpp include/updraft/agent/OwnedVm.h include/updraft/agent/VmRunner.h src/NetbootConfig.cpp src/NetbootReader.cpp src/WindowsSource.cpp include/updraft/agent/NetbootConfig.h include/updraft/agent/WindowsSource.h src/BootFiles.cpp src/NetbootPlan.cpp include/updraft/agent/BootFiles.h include/updraft/agent/NetbootPlan.h src/BootServer.cpp src/HelperLink.cpp include/updraft/agent/HelperLink.h include/updraft/agent/BootServer.h include/updraft/agent/FileFetcher.h include/updraft/agent/InstallLogStream.h include/updraft/agent/OutputChunker.h include/updraft/agent/ScriptChunk.h include/updraft/agent/ScriptResult.h include/updraft/agent/ScriptRunner.h src/SelfUpdate.cpp src/StoredValues.cpp include/updraft/agent/StoredValues.h src/PendingRelease.cpp include/updraft/agent/PendingRelease.h src/InstallLogs.cpp include/updraft/agent/SelfUpdate.h include/updraft/agent/InstallLogs.h src/ExternalInstaller.cpp src/OutputLines.cpp include/updraft/agent/ExternalInstaller.h include/updraft/agent/ExternalResult.h include/updraft/agent/CommandExecutor.h include/updraft/agent/CommandTarget.h include/updraft/agent/TelemetryCollector.h include/updraft/agent/StatePrep.h include/updraft/agent/ProxySpec.h include/updraft/agent/ServiceSpec.h include/updraft/agent/ServiceUnit.h
          src/PostureParser.cpp include/updraft/agent/PostureFact.h include/updraft/agent/PostureParser.h src/BlockDevices.cpp include/updraft/agent/BlockDevices.h src/LinuxPosture.cpp src/Posture.cpp src/PostureCollector.cpp include/updraft/agent/Posture.h include/updraft/agent/PostureCollector.h src/Machine.cpp src/PostureWindows.cpp include/updraft/agent/PostureRunner.h include/updraft/agent/BackgroundFact.h src/Bstr.h src/ComApartment.h src/Wmi.h src/DiskCollector.cpp src/LinuxDisks.cpp src/DiskWindows.cpp src/Field.cpp include/updraft/agent/DiskCollector.h
          src/AccountSystem.cpp src/MacAccounts.cpp src/LinuxAccounts.cpp src/AccountsWindows.cpp include/updraft/agent/AccountSystem.h include/updraft/agent/LinuxAccounts.h include/updraft/agent/MacAccounts.h src/SudoRules.cpp include/updraft/agent/SudoRules.h src/AccountKeeper.cpp include/updraft/agent/AdminTerms.h src/AdminTerms.cpp src/OwnRights.cpp include/updraft/agent/AccountKeeper.h
         
          src/Authenticode.h src/Authenticode.cpp src/Names.cpp src/TrustCheck.cpp src/AppImage.cpp include/updraft/agent/AppImage.h src/OpenPrograms.cpp include/updraft/agent/OpenPrograms.h src/OsUpdates.cpp src/UpdateHolds.cpp
         
         
         
          src/ProxmoxSetup.cpp include/updraft/agent/ProxmoxSetup.h
          src/BundleRunner.cpp include/updraft/agent/BundleRunner.h
          src/ScriptSecrecy.cpp include/updraft/agent/ScriptSecrecy.h
          src/Address.cpp src/NearbyConfig.cpp include/updraft/agent/NearbyConfig.h src/NearbyServer.cpp include/updraft/agent/NearbyServer.h
          src/NearbyPass.cpp include/updraft/agent/NearbyPass.h src/NearbyFetch.cpp include/updraft/agent/NearbyFetch.h
          src/Broadcaster.cpp src/WakeSender.cpp src/NetworkCard.cpp include/updraft/agent/NetworkCard.h include/updraft/agent/WakeSender.h
          src/MachineCopy.cpp include/updraft/agent/MachineCopy.h src/MachineIdentity.cpp include/updraft/agent/MachineIdentity.h src/Joining.cpp include/updraft/agent/Joining.h src/CentralSettings.cpp include/updraft/agent/CentralSettings.h src/SettingValues.cpp include/updraft/agent/SettingValues.h src/SettingChoices.cpp include/updraft/agent/SettingChoices.h
          src/OwnFile.cpp include/updraft/agent/OwnFile.h src/SettingsEndpoint.cpp include/updraft/agent/SettingsEndpoint.h src/Enrolment.cpp include/updraft/agent/Enrolment.h
          src/Catalogue.cpp include/updraft/agent/Catalogue.h src/Chosen.cpp include/updraft/agent/Chosen.h src/Removal.cpp include/updraft/agent/Removal.h
          src/SoftwareIcons.cpp include/updraft/agent/SoftwareIcons.h src/Software.cpp src/PortalEndpoint.cpp include/updraft/agent/PortalEndpoint.h src/SelfService.cpp src/HelpKeeper.cpp include/updraft/agent/HelpKeeper.h include/updraft/agent/SelfService.h
          src/TaskRunner.cpp include/updraft/agent/TaskRunner.h src/MessageKeeper.cpp include/updraft/agent/MessageKeeper.h src/MessageEndpoint.cpp include/updraft/agent/MessageEndpoint.h
          src/ComputerProbe.cpp include/updraft/agent/ComputerProbe.h
          src/ConsoleNeeds.cpp include/updraft/agent/ConsoleNeeds.h src/HomeUpdates.cpp include/updraft/agent/HomeUpdates.h src/OwnSetup.cpp include/updraft/agent/OwnSetup.h src/OwnPackage.cpp include/updraft/agent/OwnPackage.h src/OwnUpdate.cpp include/updraft/agent/OwnUpdate.h src/OwnParts.cpp include/updraft/agent/OwnParts.h
          src/WakeLine.cpp include/updraft/agent/WakeLine.h
          src/TrustKeeper.cpp include/updraft/agent/TrustKeeper.h src/CommandIntake.cpp include/updraft/agent/CommandIntake.h
          src/DeskBroker.cpp include/updraft/agent/DeskBroker.h src/ConsoleUser.cpp src/DeskEndpoint.cpp include/updraft/agent/ConsoleUser.h include/updraft/agent/DeskEndpoint.h src/SessionApp.cpp include/updraft/agent/SessionApp.h src/SessionHelper.cpp include/updraft/agent/SessionHelper.h
          src/SessionBroker.cpp include/updraft/agent/SessionAccess.h include/updraft/agent/SessionBroker.h src/TerminalBroker.cpp include/updraft/agent/TerminalBroker.h src/SessionEnding.cpp include/updraft/agent/SessionEnding.h
          src/ManageBroker.cpp include/updraft/agent/ManageBroker.h src/LineReader.cpp src/ManagedSystem.cpp src/SystemTools.cpp include/updraft/agent/ManagedSystem.h include/updraft/agent/SystemTools.h
          src/IniText.cpp src/MacPreferences.cpp src/SystemHost.cpp src/WindowsHost.cpp include/updraft/agent/IniText.h include/updraft/agent/MacPreferences.h include/updraft/agent/SystemHost.h include/updraft/agent/WindowsHost.h src/LinuxFirewall.cpp src/Listener.cpp src/MacFirewall.cpp src/UfwRule.cpp src/WindowsFirewall.cpp include/updraft/agent/LinuxFirewall.h include/updraft/agent/Listener.h include/updraft/agent/MacFirewall.h include/updraft/agent/WindowsFirewall.h src/LinuxFiles.cpp src/LinuxScreenLock.cpp src/LinuxUpdates.cpp src/MacUpdates.cpp src/PreferencePart.cpp src/RegistryPart.cpp src/SystemParts.cpp src/WindowsScreenLock.cpp src/WindowsUpdates.cpp src/WindowsValues.cpp include/updraft/agent/LinuxFiles.h include/updraft/agent/LinuxScreenLock.h include/updraft/agent/LinuxUpdates.h include/updraft/agent/MacUpdates.h include/updraft/agent/PreferencePart.h include/updraft/agent/RegistryPart.h include/updraft/agent/SystemParts.h include/updraft/agent/WindowsScreenLock.h include/updraft/agent/WindowsUpdates.h include/updraft/agent/WindowsValues.h src/SystemWindows.cpp
          src/SystemRecordFile.cpp include/updraft/agent/SystemRecordFile.h src/Access.cpp src/FilePart.cpp src/ServicePart.cpp src/SystemLimits.cpp src/MachineReports.cpp include/updraft/agent/MachineReports.h src/SystemServices.cpp include/updraft/agent/FilePart.h include/updraft/agent/ServicePart.h include/updraft/agent/SystemServices.h src/SystemRunner.cpp include/updraft/agent/SystemRunner.h
          src/SystemdMachine.cpp include/updraft/agent/SystemdMachine.h src/LaunchdMachine.cpp include/updraft/agent/LaunchdMachine.h src/Events.cpp src/WindowsMachine.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::os_packages Updraft::vm_hosts Updraft::sealed Updraft::model Updraft::state Updraft::github Updraft::transfer Updraft::uds_runtime
              Updraft::uds_persist Updraft::setup Updraft::swap Updraft::ipc Updraft::boot_net Updraft::io Updraft::httpserver Updraft::live Updraft::terminal Updraft::manage Updraft::mac_apps Updraft::settings
  PRIVATE_LIBS Updraft::certs Updraft::io_curl Updraft::pugixml Updraft::bundle Updraft::sealed_script)
set_source_files_properties(src/ConsoleNeeds.cpp PROPERTIES COMPILE_DEFINITIONS "UPDRAFT_NEEDS_MACOS=\"${UPDRAFT_NEEDS_MACOS}\";UPDRAFT_NEEDS_GLIBC=\"${UPDRAFT_NEEDS_GLIBC}\"")
if(WIN32)
  target_link_libraries(updraft_agent PRIVATE ole32 oleaut32 wbemuuid advapi32 wintrust crypt32 iphlpapi ws2_32 wtsapi32 userenv netapi32 wevtapi psapi msi)   # PostureWindows.cpp: COM, WMI, the registry; Authenticode.cpp
elseif(APPLE)
  target_link_libraries(updraft_agent PRIVATE "-framework IOKit" "-framework CoreFoundation" "-framework SystemConfiguration")   # NetworkCards.cpp, ComputerProbe.cpp
endif()
