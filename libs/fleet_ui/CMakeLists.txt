# The fleet console: models, pages and the main window. Widgets on top of the std FleetClient (QtFleetClient bridges
# it to signals) and the shared look.
updraft_add_library(fleet_ui
  SOURCES include/updraft/fleet_ui/Choices.h src/Choices.cpp include/updraft/fleet_ui/MachineAboutDialog.h src/MachineAboutDialog.cpp include/updraft/fleet_ui/ExceptionDialog.h src/ExceptionDialog.cpp include/updraft/fleet_ui/MachinesModel.h include/updraft/fleet_ui/MachineFilterModel.h include/updraft/fleet_ui/EmptyState.h
          include/updraft/fleet_ui/StatTile.h include/updraft/fleet_ui/VersionBar.h include/updraft/fleet_ui/OverviewPage.h
          include/updraft/fleet_ui/MachinesPage.h include/updraft/fleet_ui/SettingsPage.h include/updraft/fleet_ui/ConsoleWindow.h
          include/updraft/fleet_ui/PushPlanner.h include/updraft/fleet_ui/PushController.h include/updraft/fleet_ui/PushDialog.h
          include/updraft/fleet_ui/SoftwarePage.h include/updraft/fleet_ui/RolloutsPage.h include/updraft/fleet_ui/CompliancePage.h include/updraft/fleet_ui/RuleEditorDialog.h include/updraft/fleet_ui/ActivityPage.h include/updraft/fleet_ui/FleetEvents.h include/updraft/fleet_ui/RuleTextEdit.h include/updraft/fleet_ui/FleetTray.h include/updraft/fleet_ui/ScriptOutputView.h include/updraft/fleet_ui/OutputPane.h include/updraft/fleet_ui/InstallLogView.h
          include/updraft/fleet_ui/QtFleetClient.h
          include/updraft/fleet_ui/ScriptHighlighter.h include/updraft/fleet_ui/Sparkline.h include/updraft/fleet_ui/DiskPie.h include/updraft/fleet_ui/TelemetryPanel.h
          include/updraft/fleet_ui/JobsView.h include/updraft/fleet_ui/ScriptsPage.h include/updraft/fleet_ui/WorkControls.h include/updraft/fleet_ui/SecondSignature.h
          src/MachinesModel.cpp src/MachineFilterModel.cpp src/EmptyState.cpp src/StatTile.cpp src/VersionBar.cpp
          src/OverviewPage.cpp src/MachinesPage.cpp src/SettingsPage.cpp src/ConsoleWindow.cpp
          src/PushPlanner.cpp src/PushController.cpp src/PushDialog.cpp src/SoftwarePage.cpp src/RolloutsPage.cpp src/CompliancePage.cpp src/RuleEditorDialog.cpp src/ActivityPage.cpp src/FleetEvents.cpp src/RuleTextEdit.cpp src/FleetTray.cpp src/ScriptOutputView.cpp src/OutputPane.cpp src/InstallLogView.cpp src/QtFleetClient.cpp
          src/ScriptHighlighter.cpp src/Sparkline.cpp src/DiskPie.cpp src/TelemetryPanel.cpp src/JobsView.cpp src/ScriptsPage.cpp src/WorkControls.cpp src/SecondSignature.cpp
          include/updraft/fleet_ui/SecurityPanel.h src/SecurityPanel.cpp include/updraft/fleet_ui/CollectedFiles.h src/CollectedFiles.cpp include/updraft/fleet_ui/PrivateScripts.h src/PrivateScripts.cpp
          include/updraft/fleet_ui/RolloutPlansPanel.h include/updraft/fleet_ui/RolloutPlanDialog.h include/updraft/fleet_ui/RolloutPlans.h include/updraft/fleet_ui/RolloutSignDialog.h
          src/RolloutPlansPanel.cpp src/RolloutPlanDialog.cpp src/RolloutPlans.cpp src/RolloutSignDialog.cpp
          include/updraft/fleet_ui/LiveTimer.h src/LiveTimer.cpp include/updraft/fleet_ui/SavedKeysPanel.h src/SavedKeysPanel.cpp include/updraft/fleet_ui/Publishing.h src/Publishing.cpp include/updraft/fleet_ui/ServerRecordView.h include/updraft/fleet_ui/RemovedText.h src/ServerRecordView.cpp src/RemovedText.cpp
          include/updraft/fleet_ui/DeskView.h include/updraft/fleet_ui/DesktopWindow.h src/DeskView.cpp src/DesktopWindow.cpp
          include/updraft/fleet_ui/SessionWindow.h include/updraft/fleet_ui/TerminalView.h include/updraft/fleet_ui/TerminalWindow.h src/SessionWindow.cpp src/TerminalView.cpp src/TerminalWindow.cpp
          include/updraft/fleet_ui/RoleGate.h src/RoleGate.cpp include/updraft/fleet_ui/SignInDialog.h src/SignInDialog.cpp include/updraft/fleet_ui/DialogParts.h include/updraft/fleet_ui/AccountDialogs.h src/AccountDialogs.cpp include/updraft/fleet_ui/AccountsPage.h src/AccountsPage.cpp include/updraft/fleet_ui/SessionController.h src/SessionController.cpp
          include/updraft/fleet_ui/ScriptText.h include/updraft/fleet_ui/ScriptEdit.h include/updraft/fleet_ui/ScriptRun.h include/updraft/fleet_ui/ScriptDrafts.h include/updraft/fleet_ui/ScriptEditorWindow.h include/updraft/fleet_ui/ScriptDesk.h include/updraft/fleet_ui/ResultsView.h include/updraft/fleet_ui/ResultsDesk.h src/ScriptText.cpp src/ScriptEdit.cpp src/ScriptRun.cpp src/ScriptDrafts.cpp src/ScriptEditorWindow.cpp src/ScriptDesk.cpp src/ResultsView.cpp src/ResultsDesk.cpp
  PUBLIC_LIBS Updraft::packager_ui Updraft::keys Updraft::bundle Updraft::sealed_script Updraft::results Updraft::desk Updraft::desk_net Updraft::terminal Updraft::terminal_screen Updraft::fleet_client Updraft::fleet Updraft::rollout Updraft::publish Updraft::qt_convert Updraft::io_qt Updraft::ui_style Updraft::notify Qt6::Widgets)
