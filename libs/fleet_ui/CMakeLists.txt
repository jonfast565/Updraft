# The fleet console: its core, the desks its pages show, and the windows (QML module Updraft.Fleet), on top of the std
# FleetClient (QtFleetClient bridges it to signals). Qt6::Widgets is for the tray icon and the system's file dialogs only.
updraft_add_library(fleet_ui MOC
  SOURCES include/updraft/fleet_ui/AccessKeysDesk.h src/AccessKeysDesk.cpp
          include/updraft/fleet_ui/AccountForm.h src/AccountForm.cpp
          include/updraft/fleet_ui/AccountsDesk.h src/AccountsDesk.cpp
          include/updraft/fleet_ui/ActivityDesk.h src/ActivityDesk.cpp
          include/updraft/fleet_ui/AnswerMarks.h src/AnswerMarks.cpp
          include/updraft/fleet_ui/AssignDesk.h src/AssignDesk.cpp
          include/updraft/fleet_ui/AssignForm.h src/AssignForm.cpp
          include/updraft/fleet_ui/BackgroundJob.h src/BackgroundJob.cpp
          include/updraft/fleet_ui/BootProfilesForm.h src/BootProfilesForm.cpp
          include/updraft/fleet_ui/CatalogDesk.h src/CatalogDesk.cpp
          include/updraft/fleet_ui/CatalogStore.h src/CatalogStore.cpp
          include/updraft/fleet_ui/CertificateKeeper.h src/CertificateKeeper.cpp
          include/updraft/fleet_ui/ChartItem.h src/ChartItem.cpp
          include/updraft/fleet_ui/CheckKinds.h src/CheckKinds.cpp
          include/updraft/fleet_ui/ChecksModel.h src/ChecksModel.cpp
          include/updraft/fleet_ui/CollectedFiles.h src/CollectedFiles.cpp
          include/updraft/fleet_ui/CommandOutput.h src/CommandOutput.cpp
          include/updraft/fleet_ui/CommandsDesk.h src/CommandsDesk.cpp
          include/updraft/fleet_ui/ComplianceDesk.h src/ComplianceDesk.cpp
          include/updraft/fleet_ui/ComplianceFigures.h include/updraft/fleet_ui/RuleList.h src/ComplianceFigures.cpp src/RuleList.cpp
          include/updraft/fleet_ui/ConfirmDesk.h src/ConfirmDesk.cpp
          include/updraft/fleet_ui/ConsoleCore.h src/ConsoleCore.cpp
          include/updraft/fleet_ui/ConsoleDesk.h src/ConsoleDesk.cpp
          include/updraft/fleet_ui/DeskItem.h src/DeskItem.cpp
          include/updraft/fleet_ui/DeskKeys.h include/updraft/fleet_ui/DeskPane.h src/DeskKeys.cpp src/DeskPane.cpp
          include/updraft/fleet_ui/DesktopDesk.h src/DesktopDesk.cpp
          include/updraft/fleet_ui/EditorWindow.h src/EditorWindow.cpp
          include/updraft/fleet_ui/ExceptionForm.h src/ExceptionForm.cpp
          include/updraft/fleet_ui/FilesDesk.h include/updraft/fleet_ui/PictureItem.h src/FilesDesk.cpp src/PictureItem.cpp
          include/updraft/fleet_ui/FleetDesk.h src/FleetDesk.cpp
          include/updraft/fleet_ui/FleetEvents.h include/updraft/fleet_ui/FleetSnapshot.h src/FleetEvents.cpp
          include/updraft/fleet_ui/FleetHealth.h src/FleetHealth.cpp
          include/updraft/fleet_ui/FleetSettings.h src/FleetSettings.cpp
          include/updraft/fleet_ui/FleetSorting.h src/FleetSorting.cpp
          include/updraft/fleet_ui/FleetTray.h src/FleetTray.cpp
          include/updraft/fleet_ui/FleetTrust.h src/FleetTrust.cpp
          include/updraft/fleet_ui/FleetWindow.h src/FleetWindow.cpp
          include/updraft/fleet_ui/GitHubTokenForm.h src/GitHubTokenForm.cpp
          include/updraft/fleet_ui/ReleaseLibrary.h src/ReleaseLibrary.cpp
          include/updraft/fleet_ui/JobControls.h src/JobControls.cpp
          include/updraft/fleet_ui/JoinCodeForm.h src/JoinCodeForm.cpp
          include/updraft/fleet_ui/JoinDesk.h src/JoinDesk.cpp
          include/updraft/fleet_ui/JoiningDesk.h src/JoiningDesk.cpp
          include/updraft/fleet_ui/KeyRecorder.h src/KeyRecorder.cpp
          include/updraft/fleet_ui/KnownServers.h src/KnownServers.cpp
          include/updraft/fleet_ui/SetupSteps.h src/SetupSteps.cpp
          include/updraft/fleet_ui/ServersDesk.h src/ServersDesk.cpp
          include/updraft/fleet_ui/LiveTimer.h src/LiveTimer.cpp
          include/updraft/fleet_ui/LocalCopy.h src/LocalCopy.cpp
          include/updraft/fleet_ui/SchedulesDesk.h src/SchedulesDesk.cpp
          include/updraft/fleet_ui/ScriptNames.h src/ScriptNames.cpp
          include/updraft/fleet_ui/SearchWords.h
          include/updraft/fleet_ui/MachineAbout.h src/MachineAbout.cpp
          include/updraft/fleet_ui/MachineDetail.h src/MachineDetail.cpp
          include/updraft/fleet_ui/MachineFilterModel.h src/MachineFilterModel.cpp
          include/updraft/fleet_ui/MachineInstalls.h include/updraft/fleet_ui/MachineHistory.h src/MachineInstalls.cpp src/MachineHistory.cpp src/MachineLimits.cpp include/updraft/fleet_ui/MachineLimits.h
          include/updraft/fleet_ui/MachineList.h src/MachineList.cpp
          include/updraft/fleet_ui/MachineMetrics.h
          include/updraft/fleet_ui/MachineSettingsDesk.h src/MachineSettingsDesk.cpp src/Plain.cpp
          include/updraft/fleet_ui/MachineVms.h src/MachineVms.cpp
          include/updraft/fleet_ui/VmCopy.h src/VmCopy.cpp
          include/updraft/fleet_ui/MachineAccounts.h src/MachineAccounts.cpp
          include/updraft/fleet_ui/MachinesDesk.h src/MachinesDesk.cpp
          include/updraft/fleet_ui/MachinesModel.h src/MachinesModel.cpp
          include/updraft/fleet_ui/MacroForm.h src/MacroForm.cpp
          include/updraft/fleet_ui/ManageDesk.h src/ManageDesk.cpp
          include/updraft/fleet_ui/ManageList.h include/updraft/fleet_ui/ManageLog.h include/updraft/fleet_ui/ProcessList.h include/updraft/fleet_ui/ServiceList.h src/ManageList.cpp src/ManageLog.cpp src/ProcessList.cpp src/ServiceList.cpp
          include/updraft/fleet_ui/MyAccountDesk.h src/MyAccountDesk.cpp
          include/updraft/fleet_ui/NewFleetDesk.h src/NewFleetDesk.cpp
          include/updraft/fleet_ui/NoticesDesk.h src/NoticesDesk.cpp
          include/updraft/fleet_ui/AlertsDesk.h src/AlertsDesk.cpp include/updraft/fleet_ui/HelpBoard.h src/HelpBoard.cpp
          include/updraft/fleet_ui/HowLong.h src/HowLong.cpp
          include/updraft/fleet_ui/AlertsForm.h src/AlertsForm.cpp
          include/updraft/fleet_ui/AnsiText.h src/AnsiText.cpp
          include/updraft/fleet_ui/OutputDocument.h src/OutputDocument.cpp
          include/updraft/fleet_ui/OutputFeed.h src/OutputFeed.cpp
          include/updraft/fleet_ui/OverviewModel.h src/OverviewModel.cpp include/updraft/fleet_ui/SavedRoot.h src/SavedRoot.cpp include/updraft/fleet_ui/ServerKeeper.h src/ServerKeeper.cpp
          include/updraft/fleet_ui/PackageForm.h src/PackageForm.cpp
          include/updraft/fleet_ui/PlanForm.h src/PlanForm.cpp
          include/updraft/fleet_ui/PrivateScripts.h src/PrivateScripts.cpp
          include/updraft/fleet_ui/ProductList.h src/ProductList.cpp
          include/updraft/fleet_ui/Publishing.h src/Publishing.cpp
          include/updraft/fleet_ui/PublishingForm.h src/PublishingForm.cpp
          include/updraft/fleet_ui/PushAgain.h src/PushAgain.cpp
          include/updraft/fleet_ui/PushController.h src/PushController.cpp
          include/updraft/fleet_ui/PushPlan.h include/updraft/fleet_ui/PushPlanner.h src/PushPlanner.cpp
          include/updraft/fleet_ui/QtFleetClient.h src/QtFleetClient.cpp
          include/updraft/fleet_ui/Recent.h src/Recent.cpp
          include/updraft/fleet_ui/RecordForm.h include/updraft/fleet_ui/Records.h src/RecordForm.cpp
          include/updraft/fleet_ui/RemovedText.h src/RemovedText.cpp
          include/updraft/fleet_ui/ResultText.h src/ResultText.cpp
          include/updraft/fleet_ui/ResultsBoard.h src/ResultsBoard.cpp
          include/updraft/fleet_ui/ResultsDesk.h src/ResultsDesk.cpp
          include/updraft/fleet_ui/ResultsRead.h src/ResultsRead.cpp
          include/updraft/fleet_ui/ResultsSink.h include/updraft/fleet_ui/ResultsWatcher.h src/ResultsWatcher.cpp
          include/updraft/fleet_ui/ResultsWindows.h src/ResultsWindows.cpp
          include/updraft/fleet_ui/ReviewDesk.h src/ReviewDesk.cpp
          include/updraft/fleet_ui/RightsForm.h src/RightsForm.cpp
          include/updraft/fleet_ui/RoleGate.h src/RoleGate.cpp
          include/updraft/fleet_ui/RolloutPlans.h src/RolloutPlans.cpp
          include/updraft/fleet_ui/RolloutView.h
          include/updraft/fleet_ui/RolloutsDesk.h
          include/updraft/fleet_ui/RootKeyForm.h src/RootKeyForm.cpp
          include/updraft/fleet_ui/RowsModel.h 
          include/updraft/fleet_ui/RuleDocument.h src/RuleDocument.cpp
          include/updraft/fleet_ui/RuleForm.h src/RuleForm.cpp
          include/updraft/fleet_ui/RuleHighlighter.h include/updraft/fleet_ui/RuleSpan.h include/updraft/fleet_ui/RuleToken.h src/RuleHighlighter.cpp
          include/updraft/fleet_ui/RunReview.h src/RunReview.cpp
          include/updraft/fleet_ui/SavedKeysDesk.h src/SavedKeysDesk.cpp
          include/updraft/fleet_ui/KeysDesk.h src/KeysDesk.cpp
          include/updraft/fleet_ui/NewKeyForm.h src/NewKeyForm.cpp
          include/updraft/fleet_ui/LostKeyGuide.h src/LostKeyGuide.cpp
          include/updraft/fleet_ui/ScriptDesk.h src/ScriptDesk.cpp
          include/updraft/fleet_ui/ScriptDraft.h include/updraft/fleet_ui/ScriptDrafts.h src/ScriptDrafts.cpp
          include/updraft/fleet_ui/ScriptEditorDesk.h src/ScriptEditorDesk.cpp
          include/updraft/fleet_ui/EditorTabs.h src/EditorTabs.cpp
          include/updraft/fleet_ui/LimitsText.h include/updraft/fleet_ui/RunRules.h include/updraft/fleet_ui/ScriptReach.h include/updraft/fleet_ui/ScriptRunRequest.h include/updraft/fleet_ui/ScriptRuns.h src/LimitsText.cpp src/ScriptReach.cpp src/ScriptRuns.cpp
          include/updraft/fleet_ui/ScriptSource.h src/ScriptSource.cpp
          include/updraft/fleet_ui/ScriptsDesk.h src/ScriptsDesk.cpp
          include/updraft/fleet_ui/ApproverText.h include/updraft/fleet_ui/PendingWatcher.h include/updraft/fleet_ui/ReviewKey.h src/ApproverText.cpp src/PendingWatcher.cpp src/ReviewKey.cpp
          include/updraft/fleet_ui/DraftWatcher.h src/DraftWatcher.cpp
          include/updraft/fleet_ui/SecurityFacts.h src/SecurityFacts.cpp
          include/updraft/fleet_ui/SelectorModel.h src/SelectorModel.cpp
          include/updraft/fleet_ui/SendDesk.h src/SendDesk.cpp
          include/updraft/fleet_ui/SendForm.h
          include/updraft/fleet_ui/ActionForm.h include/updraft/fleet_ui/CollectForm.h include/updraft/fleet_ui/FetchForm.h include/updraft/fleet_ui/LocalAccountForm.h include/updraft/fleet_ui/MessageForm.h include/updraft/fleet_ui/PackagesForm.h src/ActionForm.cpp src/CollectForm.cpp src/FetchForm.cpp src/LocalAccountForm.cpp src/MessageForm.cpp src/PackagesForm.cpp
          include/updraft/fleet_ui/TimesForm.h src/TimesForm.cpp
          include/updraft/fleet_ui/SentCommand.h src/SentCommand.cpp
          include/updraft/fleet_ui/ServerAccount.h src/ServerAccount.cpp
          include/updraft/fleet_ui/ServerReason.h
          include/updraft/fleet_ui/SessionController.h src/SessionController.cpp
          include/updraft/fleet_ui/SessionDesk.h src/SessionDesk.cpp
          include/updraft/fleet_ui/SessionPeer.h src/SessionPeer.cpp
          include/updraft/fleet_ui/SessionWindows.h src/SessionWindows.cpp
          include/updraft/fleet_ui/SessionsList.h src/SessionsList.cpp
          include/updraft/fleet_ui/SettingsDesk.h src/SettingsDesk.cpp
          include/updraft/fleet_ui/ApproveDesk.h include/updraft/fleet_ui/SureDesk.h src/ApproveDesk.cpp src/SureDesk.cpp
          include/updraft/fleet_ui/SignInModel.h src/SignInModel.cpp
          include/updraft/fleet_ui/ApprovalQuestion.h include/updraft/fleet_ui/SureQuestion.h
          include/updraft/fleet_ui/ApprovedScripts.h include/updraft/fleet_ui/ScriptOrigin.h src/ApprovedScripts.cpp src/ScriptOrigin.cpp
          include/updraft/fleet_ui/ApproverChange.h src/ApproverChange.cpp
          include/updraft/fleet_ui/ApproversDesk.h src/ApproversDesk.cpp
          include/updraft/fleet_ui/ApprovalsDesk.h src/ApprovalsDesk.cpp
          include/updraft/fleet_ui/SoftwareDesk.h src/SoftwareDesk.cpp
          include/updraft/fleet_ui/SortingDesk.h src/SortingDesk.cpp
          include/updraft/fleet_ui/SortingForm.h src/SortingForm.cpp
          include/updraft/fleet_ui/StagedDesk.h src/StagedDesk.cpp
          include/updraft/fleet_ui/TargetModel.h src/TargetModel.cpp
          include/updraft/fleet_ui/TerminalDesk.h src/TerminalDesk.cpp
          include/updraft/fleet_ui/TerminalItem.h src/TerminalItem.cpp
          include/updraft/fleet_ui/TerminalPane.h src/TerminalPane.cpp
          include/updraft/fleet_ui/TimeSample.h
          include/updraft/fleet_ui/VmFacts.h src/VmFacts.cpp
          include/updraft/fleet_ui/VmListForm.h src/VmListForm.cpp
  PUBLIC_LIBS Updraft::packager_ui Updraft::packager Updraft::pictures Updraft::software_ui Updraft::settings_ui Updraft::ide_ui Updraft::code_edit Updraft::keys Updraft::fleet_setup Updraft::certs Updraft::bundle Updraft::sealed_script Updraft::results Updraft::desk Updraft::desk_net Updraft::terminal Updraft::manage Updraft::terminal_screen Updraft::fleet_client Updraft::fleet Updraft::rollout Updraft::publish Updraft::qt_convert Updraft::io_qt Updraft::ui_style Updraft::quick_style Updraft::notify Qt6::Widgets Qt6::Quick
  PRIVATE_LIBS Updraft::accounts)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(fleet_ui URI Updraft.Fleet QML ${_qml} NEEDS quick_style packager_ui code_edit software_ui settings_ui USES Updraft.Packager Updraft.Code Updraft.Software Updraft.Settings)
