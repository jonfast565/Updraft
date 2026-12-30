# Fleet report server: collects the agents' reports (agent config "report") and answers updraftctl fleet status.
# Standard C++20 only: the executable links no Qt (tests/no_qt_links.cmake checks it).
add_library(updraft_fleetserver STATIC FleetServer.cpp FleetServer.h DataCopies.cpp DataCopies.h MachineStore.cpp MachineStore.h CommandQueue.cpp CommandQueue.h ScheduleList.cpp ScheduleList.h Product.cpp ReportStore.cpp ReportStore.h FleetFields.cpp FleetFields.h FleetSummary.cpp FleetSummary.h ServerConfig.cpp ServerConfig.h DeskRelay.cpp DeskRelay.h UpdateFolder.cpp UpdateFolder.h UpdateNews.cpp UpdateNews.h FleetTrust.cpp FleetTrust.h OwnKey.cpp OwnKey.h AutomationApprover.cpp AutomationApprover.h ServerApprover.cpp ServerApprover.h TrustDesk.cpp TrustDesk.h Repository.cpp Repository.h FollowedReleases.cpp FollowedReleases.h ReleaseFollower.cpp ReleaseFollower.h SettingsDesk.cpp SettingsDesk.h Assignments.cpp Assignments.h ProofLedger.cpp ProofLedger.h MachineRegister.cpp OldClients.h OldClients.cpp MachineRegister.h RolloutResults.cpp RolloutResults.h
  RetentionPolicy.h Retention.cpp Retention.h RemovedData.cpp RemovedData.h AuditLog.cpp AuditLog.h AuditExport.cpp AuditExport.h
  Webhook.cpp Webhook.h SystemLog.cpp SystemLog.h Housekeeper.cpp Housekeeper.h HousekeepingOptions.cpp HousekeepingOptions.h
  FleetCare.cpp FleetCare.h MachineAbout.cpp MachineAbout.h MachineSorting.cpp MachineSorting.h WakeStore.cpp WakeStore.h DiskStore.cpp DiskStore.h AbilityStore.cpp AbilityStore.h SystemStore.cpp SystemStore.h HelpStore.cpp HelpStore.h AdminTermStore.cpp AdminTermStore.h TrustWatch.cpp TrustWatch.h HelpDesk.cpp HelpDesk.h AccountStore.cpp AccountStore.h SoftwareStore.cpp SoftwareStore.h ExceptionStore.cpp ExceptionStore.h ComplianceHistory.cpp ComplianceHistory.h ForgottenMachines.cpp ForgottenMachines.h FleetMetrics.cpp MetricsText.cpp FleetMetrics.h MetricsText.h
          PendingCommands.cpp PendingCommands.h CommandDrafts.cpp CommandDrafts.h LiveChannel.cpp LiveChannelAgent.cpp LiveChannel.h
  MachineChanges.cpp MachineChanges.h AlertStore.cpp AlertStore.h AlertSender.cpp AlertSender.h AlertMessage.cpp AlertMessage.h AlertDesk.cpp AlertDesk.h
  McpTools.cpp McpTools.h McpEdits.cpp McpEdits.h McpAnswer.cpp McpAnswer.h McpDoor.cpp McpDoor.h
  ClientGrants.cpp ClientGrants.h Later.cpp OAuthDoor.cpp OAuthDoor.h OAuthPages.cpp OAuthPages.h
  AccountsApi.cpp AccountsApi.h Caller.h UserCommand.cpp UserCommand.h SetupCommand.cpp SetupCommand.h EventLog.h)
target_include_directories(updraft_fleetserver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(updraft_fleetserver PUBLIC Updraft::base Updraft::model Updraft::certs Updraft::httpserver Updraft::gopher_server Updraft::fleet Updraft::db Updraft::io Updraft::io_curl Updraft::desk_relay Updraft::live_server Updraft::accounts Updraft::mcp Updraft::keys Updraft::publish Updraft::github Updraft::mail Updraft::sealed_script)
add_executable(updraft-fleet-server FleetServerMain.cpp main.cpp)
updraft_program_version(updraft-fleet-server "Updraft fleet server")
set_target_properties(updraft-fleet-server PROPERTIES OUTPUT_NAME updraftfleetd)   # what it is called when installed
target_link_libraries(updraft-fleet-server PRIVATE updraft_fleetserver Updraft::io)
if(TARGET Updraft::db_postgres)
  target_link_libraries(updraft-fleet-server PRIVATE Updraft::db_postgres)
  target_compile_definitions(updraft-fleet-server PRIVATE UPDRAFT_HAVE_POSTGRES)
endif()
install(TARGETS updraft-fleet-server RUNTIME DESTINATION bin COMPONENT server)   # the server installers only
