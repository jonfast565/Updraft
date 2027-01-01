# The console's sessions with one machine: its screen, a terminal, its services, processes and log, its files (QML module Updraft.Fleet.Sessions, types only).
updraft_add_library(session_ui MOC
  SOURCES
          include/updraft/session_ui/DeskItem.h src/DeskItem.cpp
          include/updraft/session_ui/DeskKeys.h include/updraft/session_ui/DeskPane.h src/DeskKeys.cpp src/DeskPane.cpp
          include/updraft/session_ui/DesktopDesk.h src/DesktopDesk.cpp
          include/updraft/session_ui/DiskDesk.h src/DiskDesk.cpp src/disk/DiskHost.h src/disk/DiskGoes.h src/disk/DiskGoes.cpp src/disk/DiskMay.h src/disk/DiskMay.cpp src/disk/DiskOrders.h src/disk/DiskOrders.cpp include/updraft/session_ui/DiskFinder.h src/DiskFinder.cpp include/updraft/session_ui/DiskFolder.h src/DiskFolder.cpp include/updraft/session_ui/DiskName.h src/DiskName.cpp include/updraft/session_ui/TransferBoard.h src/TransferBoard.cpp include/updraft/session_ui/GotFiles.h src/GotFiles.cpp include/updraft/session_ui/TransfersDesk.h src/TransfersDesk.cpp include/updraft/session_ui/DiskInspector.h src/DiskInspector.cpp include/updraft/session_ui/DiskTree.h src/DiskTree.cpp include/updraft/session_ui/DiskWords.h src/DiskWords.cpp
          include/updraft/session_ui/DeskReasons.h src/DeskReasons.cpp
          include/updraft/session_ui/SoundLineModel.h src/SoundLineModel.cpp include/updraft/session_ui/SoundReasons.h src/SoundReasons.cpp
          include/updraft/session_ui/KeyRecorder.h src/KeyRecorder.cpp
 src/MachineLimits.cpp include/updraft/session_ui/MachineLimits.h
          include/updraft/session_ui/ManageDesk.h src/ManageDesk.cpp
          include/updraft/session_ui/ManageList.h include/updraft/session_ui/ManageLog.h include/updraft/session_ui/ProcessList.h include/updraft/session_ui/ServiceList.h src/ManageList.cpp src/ManageLog.cpp src/ProcessList.cpp src/ServiceList.cpp
          include/updraft/session_ui/SessionDesk.h src/SessionDesk.cpp
          include/updraft/session_ui/SessionPeer.h src/SessionPeer.cpp
          include/updraft/session_ui/SessionWindows.h src/SessionWindows.cpp
          include/updraft/session_ui/ApproveDesk.h include/updraft/session_ui/SureDesk.h src/ApproveDesk.cpp src/SureDesk.cpp
          include/updraft/session_ui/TerminalDesk.h src/TerminalDesk.cpp
          include/updraft/session_ui/TerminalItem.h src/TerminalItem.cpp
          include/updraft/session_ui/TerminalPane.h src/TerminalPane.cpp
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::sealed Updraft::console_core Updraft::fleet_forms Updraft::packager_ui Updraft::keys Updraft::certs Updraft::desk Updraft::desk_net Updraft::terminal Updraft::manage Updraft::files Updraft::file_post Updraft::file_session Updraft::terminal_screen Updraft::fleet Updraft::qt_convert Updraft::ui_style Updraft::quick_style Qt6::Widgets Qt6::Quick)
updraft_add_qml(session_ui URI Updraft.Fleet.Sessions NEEDS console_core fleet_forms packager_ui quick_style USES Updraft.Style Updraft.Fleet.Core Updraft.Fleet.Forms Updraft.Packager)
