# The fleet console: models, pages and the main window. Widgets on top of the std FleetClient (QtFleetClient bridges
# it to signals) and the shared look.
updraft_add_library(fleet_ui
  SOURCES include/updraft/fleet_ui/MachinesModel.h include/updraft/fleet_ui/MachineFilterModel.h include/updraft/fleet_ui/EmptyState.h
          include/updraft/fleet_ui/StatTile.h include/updraft/fleet_ui/VersionBar.h include/updraft/fleet_ui/OverviewPage.h
          include/updraft/fleet_ui/MachinesPage.h include/updraft/fleet_ui/SettingsPage.h include/updraft/fleet_ui/ConsoleWindow.h
          include/updraft/fleet_ui/PushPlanner.h include/updraft/fleet_ui/PushController.h include/updraft/fleet_ui/PushDialog.h
          include/updraft/fleet_ui/SoftwarePage.h include/updraft/fleet_ui/RolloutsPage.h include/updraft/fleet_ui/CompliancePage.h include/updraft/fleet_ui/RuleEditorDialog.h include/updraft/fleet_ui/ActivityPage.h include/updraft/fleet_ui/FleetEvents.h include/updraft/fleet_ui/RuleTextEdit.h include/updraft/fleet_ui/FleetTray.h include/updraft/fleet_ui/ScriptOutputView.h include/updraft/fleet_ui/OutputPane.h include/updraft/fleet_ui/InstallLogView.h
          include/updraft/fleet_ui/QtFleetClient.h
          include/updraft/fleet_ui/ScriptHighlighter.h include/updraft/fleet_ui/Sparkline.h include/updraft/fleet_ui/DiskPie.h include/updraft/fleet_ui/TelemetryPanel.h
          include/updraft/fleet_ui/JobsView.h include/updraft/fleet_ui/ScriptsPage.h
          src/MachinesModel.cpp src/MachineFilterModel.cpp src/EmptyState.cpp src/StatTile.cpp src/VersionBar.cpp
          src/OverviewPage.cpp src/MachinesPage.cpp src/SettingsPage.cpp src/ConsoleWindow.cpp
          src/PushPlanner.cpp src/PushController.cpp src/PushDialog.cpp src/SoftwarePage.cpp src/RolloutsPage.cpp src/CompliancePage.cpp src/RuleEditorDialog.cpp src/ActivityPage.cpp src/FleetEvents.cpp src/RuleTextEdit.cpp src/FleetTray.cpp src/ScriptOutputView.cpp src/OutputPane.cpp src/InstallLogView.cpp src/QtFleetClient.cpp
          src/ScriptHighlighter.cpp src/Sparkline.cpp src/DiskPie.cpp src/TelemetryPanel.cpp src/JobsView.cpp src/ScriptsPage.cpp
  PUBLIC_LIBS Updraft::fleet_client Updraft::fleet Updraft::publish Updraft::qt_convert Updraft::io_qt Updraft::ui_style Updraft::notify Qt6::Widgets)
