# The console's pages about people and trust: accounts, keys, who may approve, joining, and a new fleet (QML module Updraft.Fleet.People,
# types only).
updraft_add_library(people_ui MOC
  SOURCES include/updraft/people_ui/AccessKeysDesk.h src/AccessKeysDesk.cpp
          include/updraft/people_ui/AccountForm.h src/AccountForm.cpp
          include/updraft/people_ui/AccountsDesk.h src/AccountsDesk.cpp
          include/updraft/people_ui/FleetDesk.h src/FleetDesk.cpp
          include/updraft/people_ui/GitHubTokenForm.h src/GitHubTokenForm.cpp
          include/updraft/people_ui/JoinCodeForm.h src/JoinCodeForm.cpp
          include/updraft/people_ui/JoiningDesk.h src/JoiningDesk.cpp
          include/updraft/people_ui/MyAccountDesk.h src/MyAccountDesk.cpp
          include/updraft/people_ui/NewFleetDesk.h src/NewFleetDesk.cpp
 include/updraft/people_ui/SavedRoot.h src/SavedRoot.cpp
          include/updraft/people_ui/RootKeyForm.h src/RootKeyForm.cpp
          include/updraft/people_ui/SavedKeysDesk.h src/SavedKeysDesk.cpp
          include/updraft/people_ui/KeysDesk.h src/KeysDesk.cpp
          include/updraft/people_ui/NewKeyForm.h src/NewKeyForm.cpp
          include/updraft/people_ui/LostKeyGuide.h src/LostKeyGuide.cpp
          include/updraft/people_ui/SessionsList.h src/SessionsList.cpp
          include/updraft/people_ui/ApproversDesk.h src/ApproversDesk.cpp src/approvers/ApproverRows.cpp src/approvers/ApproverRows.h src/approvers/ChosenApprover.cpp src/approvers/ChosenApprover.h src/approvers/ListCheck.cpp src/approvers/ListCheck.h
  PUBLIC_LIBS Updraft::base Updraft::console_core Updraft::fleet_forms Updraft::keys Updraft::fleet_setup Updraft::certs Updraft::fleet_client Updraft::fleet Updraft::qt_convert Updraft::ui_style Qt6::Widgets Qt6::Quick
  PRIVATE_LIBS Updraft::accounts)
updraft_add_qml(people_ui URI Updraft.Fleet.People NEEDS console_core fleet_forms USES Updraft.Style Updraft.Fleet.Core Updraft.Fleet.Forms)
