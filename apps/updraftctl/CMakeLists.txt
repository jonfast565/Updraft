add_executable(updraftctl main.cpp Publish.cpp Publish.h External.cpp External.h Fleet.cpp Fleet.h RolloutCommand.cpp RolloutCommand.h HttpSync.cpp HttpSync.h NativePackaging.cpp NativePackaging.h PackageScript.cpp PackageScript.h AgentCommand.cpp AgentCommand.h SfxCommand.cpp SfxCommand.h WindowsFiles.cpp WindowsFiles.h
          SecondApproval.cpp SecondApproval.h KeyCommand.cpp KeyCommand.h CertCommand.cpp CertCommand.h CatalogCommand.cpp CatalogCommand.h TrustPlace.cpp TrustPlace.h TrustOption.cpp TrustOption.h BundleCommand.cpp BundleCommand.h RulesCommand.cpp RulesCommand.h
          Login.cpp Login.h TokenFile.cpp TokenFile.h FleetProfile.cpp FleetProfile.h AlertsCommand.cpp AccessKeysCommand.cpp AccessKeysCommand.h DraftsCommand.cpp DraftsCommand.h Question.cpp Question.h NamedMachines.cpp NamedMachines.h AutomationCommand.cpp AutomationCommand.h HelpCommand.cpp HelpCommand.h AlertsCommand.h ChangesCommand.cpp ChangesCommand.h CareCommand.cpp CareCommand.h SortingCommand.cpp SortingCommand.h AssignCommand.cpp AssignCommand.h MachinesCommand.cpp MachinesCommand.h EnrolCommand.cpp EnrolCommand.h DoctorCommand.cpp DoctorCommand.h WakeCommand.cpp WakeCommand.h
          PackagesOption.cpp PackagesOption.h ScriptOption.cpp ScriptOption.h TimesOption.cpp TimesOption.h SchedulesCommand.cpp SchedulesCommand.h SealedCommand.cpp SealedCommand.h ResultsCommand.cpp ResultsCommand.h)
updraft_program_version(updraftctl "Updraft command line")
if(APPLE)
  target_sources(updraftctl PRIVATE MacPackaging.cpp MacPackaging.h)
  target_compile_definitions(updraftctl PRIVATE UPDRAFT_MAC_PACKAGING)
endif()
target_link_libraries(updraftctl PRIVATE Updraft::uds_lang Updraft::uds_runtime Updraft::package Updraft::ipc Updraft::publish Updraft::keys Updraft::legacy Updraft::github Updraft::fleet Updraft::rollout Updraft::model Updraft::io_curl
          Updraft::fleet_client Updraft::packager Updraft::agent
          Updraft::results Updraft::bundle Updraft::sealed Updraft::sealed_script Updraft::osv)
install(TARGETS updraftctl RUNTIME DESTINATION bin COMPONENT agent)
install(TARGETS updraftctl RUNTIME DESTINATION bin COMPONENT console)   # signing and pushing commands
updraft_codesign(updraftctl)
