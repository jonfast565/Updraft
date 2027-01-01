# The console without its windows: who is signed in, what waits, scripts, results and rollouts. ConsoleCore is the one place that approves
# and sends (QML module Updraft.Fleet.Core, types only).
updraft_add_library(console_core MOC
  SOURCES
          include/updraft/console_core/CommandSender.h src/CommandSender.cpp include/updraft/console_core/MachineOrders.h src/MachineOrders.cpp include/updraft/console_core/ServerCalls.h src/ServerCalls.cpp src/ConsoleLinks.h src/ConsoleLinks.cpp
          include/updraft/console_core/ConsoleCore.h src/ConsoleCore.cpp
          include/updraft/console_core/FleetEvents.h include/updraft/console_core/FleetSnapshot.h src/FleetEvents.cpp
          include/updraft/console_core/FleetHealth.h src/FleetHealth.cpp
          include/updraft/console_core/FleetSettings.h src/FleetSettings.cpp
          include/updraft/console_core/JoinDesk.h src/JoinDesk.cpp
          include/updraft/console_core/ScriptNames.h src/ScriptNames.cpp
          include/updraft/console_core/MachineMetrics.h
          include/updraft/console_core/MachineAccounts.h src/MachineAccounts.cpp
          include/updraft/console_core/HowLong.h src/HowLong.cpp
          include/updraft/console_core/Publishing.h src/Publishing.cpp
          include/updraft/console_core/PushAgain.h src/PushAgain.cpp
          include/updraft/console_core/PushController.h src/PushController.cpp
          include/updraft/console_core/SendWish.h
          include/updraft/console_core/ResultsDesk.h src/ResultsDesk.cpp
 include/updraft/console_core/ResultsWatcher.h src/ResultsWatcher.cpp
          include/updraft/console_core/RolloutPlans.h src/RolloutPlans.cpp
          src/rollouts/RolloutPart.cpp src/rollouts/PolicyRelease.cpp src/rollouts/RingSender.cpp src/rollouts/RecallSender.cpp src/rollouts/RolloutQuestions.cpp
          include/updraft/console_core/RolloutView.h
          include/updraft/console_core/ScriptDesk.h src/ScriptDesk.cpp
 include/updraft/console_core/ScriptReach.h include/updraft/console_core/ScriptRunRequest.h include/updraft/console_core/ScriptRuns.h src/ScriptReach.cpp src/ScriptRuns.cpp
 include/updraft/console_core/PendingWatcher.h src/PendingWatcher.cpp
          include/updraft/console_core/DraftWatcher.h src/DraftWatcher.cpp
          include/updraft/console_core/ServerAccount.h src/ServerAccount.cpp
          include/updraft/console_core/ApprovalQuestion.h
          include/updraft/console_core/ApprovedScripts.h include/updraft/console_core/ScriptOrigin.h src/ApprovedScripts.cpp src/ScriptOrigin.cpp
  PUBLIC_LIBS Updraft::base Updraft::files Updraft::model Updraft::fleet_forms Updraft::code_edit Updraft::keys Updraft::results Updraft::fleet Updraft::rollout Updraft::publish Updraft::qt_convert Updraft::ui_style Qt6::Widgets Qt6::Quick)
updraft_add_qml(console_core URI Updraft.Fleet.Core NEEDS fleet_forms USES Updraft.Style Updraft.Fleet.Forms)
