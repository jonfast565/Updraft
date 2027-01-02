# The fleet console: its core, the desks its pages show, and the windows (QML module Updraft.Fleet), on top of the std
# FleetClient (QtFleetClient bridges it to signals). Qt6::Widgets is for the tray icon and the system's file dialogs only.
updraft_add_library(fleet_ui MOC
  SOURCES
          include/updraft/fleet_ui/ActivityDesk.h src/ActivityDesk.cpp
          include/updraft/fleet_ui/AnswerMarks.h src/AnswerMarks.cpp
          include/updraft/fleet_ui/CertificateKeeper.h src/CertificateKeeper.cpp
          include/updraft/fleet_ui/CheckKinds.h src/CheckKinds.cpp
          include/updraft/fleet_ui/ChecksModel.h src/ChecksModel.cpp
          include/updraft/fleet_ui/CommandOutput.h src/CommandOutput.cpp
          include/updraft/fleet_ui/CommandsDesk.h src/CommandsDesk.cpp
          include/updraft/fleet_ui/ComplianceDesk.h src/ComplianceDesk.cpp src/compliance/RuleFiles.cpp src/compliance/RuleFiles.h src/compliance/TickedMachines.cpp src/compliance/TickedMachines.h
          include/updraft/fleet_ui/ComplianceFigures.h include/updraft/fleet_ui/RuleList.h src/ComplianceFigures.cpp src/RuleList.cpp
          include/updraft/fleet_ui/ConfirmDesk.h src/ConfirmDesk.cpp
          include/updraft/fleet_ui/ConsoleDesk.h src/ConsoleDesk.cpp src/console/CertificateLinks.cpp src/console/CertificateLinks.h src/console/NoticeLine.cpp src/console/NoticeLine.h src/console/PageLinks.cpp src/console/PageLinks.h src/console/PageQuestions.cpp src/console/PageQuestions.h src/console/PlaceNames.cpp src/console/PlaceNames.h src/console/ServerStanding.cpp src/console/ServerStanding.h src/console/SetupGuide.cpp src/console/SetupGuide.h
          include/updraft/fleet_ui/EditorWindow.h src/EditorWindow.cpp
          include/updraft/fleet_ui/ExceptionForm.h src/ExceptionForm.cpp
          include/updraft/fleet_ui/FilesDesk.h include/updraft/fleet_ui/PictureItem.h src/FilesDesk.cpp src/PictureItem.cpp
          include/updraft/fleet_ui/FleetTray.h src/FleetTray.cpp
          include/updraft/fleet_ui/FleetWindow.h src/FleetWindow.cpp
          include/updraft/fleet_ui/SetupSteps.h src/SetupSteps.cpp
          include/updraft/fleet_ui/FoundServers.h src/FoundServers.cpp
          include/updraft/fleet_ui/ServersDesk.h src/ServersDesk.cpp
          include/updraft/fleet_ui/SchedulesDesk.h src/SchedulesDesk.cpp
          include/updraft/fleet_ui/SearchWords.h
          include/updraft/fleet_ui/MachineAbout.h src/MachineAbout.cpp
          include/updraft/fleet_ui/MachineDetail.h src/MachineDetail.cpp
          include/updraft/fleet_ui/MachineDetails.h src/MachineDetails.cpp
          include/updraft/fleet_ui/MachineFilterModel.h src/MachineFilterModel.cpp
          include/updraft/fleet_ui/MachineInstalls.h include/updraft/fleet_ui/MachineHistory.h src/MachineInstalls.cpp src/MachineHistory.cpp
          include/updraft/fleet_ui/MachineList.h src/MachineList.cpp
          include/updraft/fleet_ui/MachineSettingsDesk.h src/MachineSettingsDesk.cpp src/settings/PlaceOffers.cpp src/settings/SettingPlaces.cpp src/settings/SettingsApproval.cpp src/settings/SettingStands.cpp src/Plain.cpp
          include/updraft/fleet_ui/MachinePools.h src/MachinePools.cpp
          include/updraft/fleet_ui/MachineVms.h src/MachineVms.cpp
          include/updraft/fleet_ui/VmCopy.h src/VmCopy.cpp
          include/updraft/fleet_ui/MachinesDesk.h src/MachinesDesk.cpp src/machines/ChosenMachines.cpp src/machines/ChosenMachines.h src/machines/ConditionSearch.cpp src/machines/ConditionSearch.h src/machines/ValueFilter.cpp src/machines/ValueFilter.h
          include/updraft/fleet_ui/NoticesDesk.h src/NoticesDesk.cpp
          include/updraft/fleet_ui/AlertsDesk.h src/AlertsDesk.cpp include/updraft/fleet_ui/HelpBoard.h src/HelpBoard.cpp
          include/updraft/fleet_ui/AlertsForm.h src/AlertsForm.cpp
          include/updraft/fleet_ui/OverviewModel.h src/OverviewModel.cpp include/updraft/fleet_ui/ServerKeeper.h src/ServerKeeper.cpp
          include/updraft/fleet_ui/PublishingForm.h src/PublishingForm.cpp
          include/updraft/fleet_ui/ResultsWindows.h src/ResultsWindows.cpp
          include/updraft/fleet_ui/ReviewDesk.h src/ReviewDesk.cpp
          include/updraft/fleet_ui/RolloutsDesk.h
          include/updraft/fleet_ui/RunReview.h src/RunReview.cpp
          include/updraft/fleet_ui/ScriptDraft.h include/updraft/fleet_ui/ScriptDrafts.h src/ScriptDrafts.cpp
          include/updraft/fleet_ui/ScriptEditorDesk.h src/ScriptEditorDesk.cpp
          include/updraft/fleet_ui/EditorTabs.h src/EditorTabs.cpp
          include/updraft/fleet_ui/LimitsText.h include/updraft/fleet_ui/RunRules.h src/LimitsText.cpp
          include/updraft/fleet_ui/ScriptSource.h src/ScriptSource.cpp
          include/updraft/fleet_ui/ScriptsDesk.h src/ScriptsDesk.cpp
 include/updraft/fleet_ui/ReviewKey.h src/ReviewKey.cpp
          include/updraft/fleet_ui/SecurityFacts.h src/SecurityFacts.cpp
          include/updraft/fleet_ui/SendDesk.h src/SendDesk.cpp src/send/ParcelPost.h src/send/ParcelPost.cpp
 include/updraft/fleet_ui/LocalAccountForm.h src/LocalAccountForm.cpp
          include/updraft/fleet_ui/SettingsDesk.h src/SettingsDesk.cpp
          include/updraft/fleet_ui/SignInModel.h src/SignInModel.cpp
          include/updraft/fleet_ui/StagedDesk.h src/StagedDesk.cpp
  PUBLIC_LIBS Updraft::people_ui Updraft::catalog_ui Updraft::session_ui Updraft::console_core Updraft::fleet_forms Updraft::packager_ui Updraft::packager Updraft::pictures Updraft::software_ui Updraft::settings_ui Updraft::ide_ui Updraft::code_edit Updraft::keys Updraft::fleet_setup Updraft::fleet_find Updraft::certs Updraft::bundle Updraft::sealed_script Updraft::results Updraft::desk Updraft::desk_net Updraft::terminal Updraft::manage Updraft::terminal_screen Updraft::fleet_client Updraft::fleet Updraft::rollout Updraft::publish Updraft::qt_convert Updraft::io_qt Updraft::ui_style Updraft::quick_style Updraft::notify Qt6::Widgets Qt6::Quick
  PRIVATE_LIBS Updraft::accounts Updraft::file_post Updraft::files)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(fleet_ui URI Updraft.Fleet QML ${_qml} NEEDS fleet_forms console_core session_ui catalog_ui people_ui quick_style packager_ui code_edit software_ui settings_ui USES Updraft.Fleet.Forms Updraft.Fleet.Core Updraft.Fleet.Sessions Updraft.Fleet.Catalog Updraft.Fleet.People Updraft.Packager Updraft.Code Updraft.Software Updraft.Settings)
