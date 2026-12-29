add_executable(updraftctl Cli.cpp Common.cpp CtlMain.cpp CtlMain.h ConsoleHost.cpp Grammar.cpp Loaded.cpp ScriptCommands.cpp TraceHost.cpp main.cpp GitHub.cpp PolicyEdit.cpp PublishCommands.cpp ReleaseUpload.cpp PublishCommands.h ExternalCommand.cpp ExternalCommand.h InstallerCommand.cpp InstallerCommand.h Admin.cpp Confirmation.cpp FleetCommand.cpp SnapshotFirst.cpp Verbs.cpp FleetCommand.h RolloutCommand.cpp RolloutVerbs.cpp RolloutCommand.h HttpSync.cpp HttpSync.h LinuxPackage.cpp LinuxPackageCommand.cpp NativePackaging.cpp LinuxPackage.h NativePackaging.h Spec.h PackageScript.cpp PackageScript.h AgentCommand.cpp JobFollower.cpp Requests.cpp AgentCommand.h SfxCommand.cpp SfxCommand.h WindowsFiles.cpp WindowsFiles.h
          SecondApproval.cpp SecondApproval.h KeyCommand.cpp KeyCommand.h CertCommand.cpp CertCommand.h CatalogCommand.cpp CatalogEdit.cpp CatalogCommand.h TrustPlace.cpp TrustPlace.h TrustOption.cpp TrustOption.h BundleCommand.cpp BundleCommand.h RulesCommand.cpp RulesCommand.h
          LoginCommand.cpp LoginCommand.h TokenFile.cpp TokenFile.h FleetProfile.cpp FleetProfile.h AlertsCommand.cpp ReleasesCommand.cpp ReleasesCommand.h AccessKeysCommand.cpp AccessKeysCommand.h DraftsCommand.cpp DraftsCommand.h Question.cpp Question.h NamedMachines.cpp NamedMachines.h AutomationCommand.cpp AutomationCommand.h HelpCommand.cpp HelpCommand.h AlertsCommand.h ChangesCommand.cpp ChangesCommand.h CareCommand.cpp CareCommand.h SortingCommand.cpp SortingCommand.h AssignCommand.cpp AssignCommand.h MachinesCommand.cpp MachinesCommand.h EnrolCommand.cpp EnrolCommand.h DoctorCommand.cpp DoctorCommand.h WakeCommand.cpp WakeCommand.h
          PackagesOption.cpp PackagesOption.h ScriptOption.cpp ScriptOption.h MessageOption.cpp TimesOption.cpp MessageOption.h TimesOption.h SchedulesCommand.cpp SchedulesCommand.h SealedCommand.cpp SealedCommand.h AdminLoop.cpp ResultsCommand.cpp ResultsCommandRunner.cpp ResultsCommand.h)
updraft_program_version(updraftctl "Updraft command line")
if(APPLE)
  target_sources(updraftctl PRIVATE AppBuild.cpp InstallerBuild.cpp MacPackaging.cpp Tools.cpp MacPackaging.h)
  target_compile_definitions(updraftctl PRIVATE UPDRAFT_MAC_PACKAGING)
endif()
target_link_libraries(updraftctl PRIVATE Updraft::uds_lang Updraft::uds_runtime Updraft::package Updraft::ipc Updraft::publish Updraft::keys Updraft::legacy Updraft::github Updraft::fleet Updraft::rollout Updraft::model Updraft::io_curl
          Updraft::fleet_client Updraft::installers Updraft::packager Updraft::agent
          Updraft::results Updraft::bundle Updraft::sealed Updraft::sealed_script Updraft::osv)
install(TARGETS updraftctl RUNTIME DESTINATION bin COMPONENT agent)
install(TARGETS updraftctl RUNTIME DESTINATION bin COMPONENT console)   # signing and pushing commands
updraft_codesign(updraftctl)
