# What the console's forms, lists and results are made of: C++ models that know a fleet, but not who is signed in to it (QML module
# Updraft.Fleet.Forms, types only). QtFleetClient bridges the std FleetClient to signals. The console's libraries share the namespace fleet_ui.
updraft_add_library(fleet_forms MOC
  SOURCES
          include/updraft/fleet_forms/BackgroundJob.h src/BackgroundJob.cpp
          include/updraft/fleet_forms/BootProfilesForm.h src/BootProfilesForm.cpp
          include/updraft/fleet_forms/ChartItem.h src/ChartItem.cpp
          include/updraft/fleet_forms/CollectedFiles.h src/CollectedFiles.cpp
          include/updraft/fleet_forms/FleetSorting.h src/FleetSorting.cpp
          include/updraft/fleet_forms/FleetTrust.h src/FleetTrust.cpp
          include/updraft/fleet_forms/JobControls.h src/JobControls.cpp
          include/updraft/fleet_forms/KnownServers.h src/KnownServers.cpp
          include/updraft/fleet_forms/LiveTimer.h src/LiveTimer.cpp
          include/updraft/fleet_forms/LocalCopy.h src/LocalCopy.cpp
          include/updraft/fleet_forms/MachinesModel.h src/MachinesModel.cpp
          include/updraft/fleet_forms/MacroForm.h src/MacroForm.cpp
          include/updraft/fleet_forms/AnsiText.h src/AnsiText.cpp
          include/updraft/fleet_forms/OutputDocument.h src/OutputDocument.cpp
          include/updraft/fleet_forms/OutputFeed.h src/OutputFeed.cpp
          include/updraft/fleet_forms/PlanForm.h src/PlanForm.cpp
          include/updraft/fleet_forms/PrivateScripts.h src/PrivateScripts.cpp
          include/updraft/fleet_forms/PushPlan.h include/updraft/fleet_forms/PushPlanner.h src/PushPlanner.cpp
          include/updraft/fleet_forms/QtFleetClient.h src/QtFleetClient.cpp
          include/updraft/fleet_forms/Recent.h src/Recent.cpp
          include/updraft/fleet_forms/RecordForm.h include/updraft/fleet_forms/Records.h src/RecordForm.cpp
          include/updraft/fleet_forms/RemovedText.h src/RemovedText.cpp
          include/updraft/fleet_forms/ResultText.h src/ResultText.cpp
          include/updraft/fleet_forms/ResultsBoard.h src/ResultsBoard.cpp
          include/updraft/fleet_forms/ResultsRead.h src/ResultsRead.cpp
          include/updraft/fleet_forms/ResultsSink.h
          include/updraft/fleet_forms/RightsForm.h src/RightsForm.cpp
          include/updraft/fleet_forms/RoleGate.h src/RoleGate.cpp
          include/updraft/fleet_forms/RowsModel.h
          include/updraft/fleet_forms/RuleDocument.h src/RuleDocument.cpp
          include/updraft/fleet_forms/RuleForm.h src/RuleForm.cpp src/rule/RuleFix.cpp src/rule/RuleFix.h src/rule/RuleText.cpp src/rule/RuleText.h
          include/updraft/fleet_forms/RuleHighlighter.h include/updraft/fleet_forms/RuleSpan.h include/updraft/fleet_forms/RuleToken.h src/RuleHighlighter.cpp
          include/updraft/fleet_forms/ApproverText.h src/ApproverText.cpp
          include/updraft/fleet_forms/SelectorModel.h src/SelectorModel.cpp
          include/updraft/fleet_forms/SendForm.h
          include/updraft/fleet_forms/ActionForm.h include/updraft/fleet_forms/CollectForm.h include/updraft/fleet_forms/FetchForm.h include/updraft/fleet_forms/MessageForm.h include/updraft/fleet_forms/PackagesForm.h src/ActionForm.cpp src/CollectForm.cpp src/FetchForm.cpp src/MessageForm.cpp src/PackagesForm.cpp
          include/updraft/fleet_forms/FileForm.h src/FileForm.cpp
          include/updraft/fleet_forms/TimesForm.h src/TimesForm.cpp
          include/updraft/fleet_forms/SentCommand.h src/SentCommand.cpp
          include/updraft/fleet_forms/ServerReason.h
          include/updraft/fleet_forms/SessionController.h src/SessionController.cpp
 include/updraft/fleet_forms/SureQuestion.h
          include/updraft/fleet_forms/ApproverChange.h src/ApproverChange.cpp
          include/updraft/fleet_forms/ApprovalsDesk.h src/ApprovalsDesk.cpp
          include/updraft/fleet_forms/TargetModel.h src/TargetModel.cpp
          include/updraft/fleet_forms/TimeSample.h
          include/updraft/fleet_forms/VmFacts.h src/VmFacts.cpp
          include/updraft/fleet_forms/VmListForm.h src/VmListForm.cpp
  PUBLIC_LIBS Updraft::base Updraft::files Updraft::model Updraft::secret_store Updraft::code_edit Updraft::keys Updraft::certs Updraft::bundle Updraft::sealed_script Updraft::results Updraft::fleet_client Updraft::fleet Updraft::rollout Updraft::qt_convert Updraft::io_qt Updraft::ui_style Updraft::quick_style Qt6::Widgets Qt6::Quick)
updraft_add_qml(fleet_forms URI Updraft.Fleet.Forms NEEDS quick_style code_edit USES Updraft.Style Updraft.Code)
