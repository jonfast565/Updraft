set(_ui_private)
if(APPLE)
  list(APPEND _ui_private "-framework AppKit")   # StayOnTop
  set(_stay_on_top src/StayOnTopMac.mm)
elseif(HAIKU)
  list(APPEND _ui_private be)
  set(_stay_on_top src/StayOnTopHaiku.cpp src/SystemWindow.cpp)
else()
  set(_stay_on_top src/StayOnTop.cpp)
endif()
updraft_add_library(ui MOC
  SOURCES include/updraft/ui/Notice.h src/Notice.cpp include/updraft/ui/TrayController.h src/TrayController.cpp
          include/updraft/ui/QtAgentClient.h src/QtAgentClient.cpp include/updraft/ui/SingleInstance.h src/SingleInstance.cpp
          include/updraft/ui/ProductView.h src/ProductView.cpp include/updraft/ui/FilesAtWork.h src/FilesAtWork.cpp include/updraft/ui/WorkWords.h src/WorkWords.cpp
          include/updraft/ui/Moments.h src/Moments.cpp include/updraft/ui/Setup.h src/Setup.cpp
          include/updraft/ui/UpdatesModel.h src/UpdatesModel.cpp include/updraft/ui/ProductPage.h src/ProductPage.cpp
          include/updraft/ui/HistoryModel.h src/HistoryModel.cpp include/updraft/ui/AgentDesk.h src/AgentDesk.cpp
          include/updraft/ui/PortalLink.h src/PortalLink.cpp include/updraft/ui/SoftwareDesk.h src/SoftwareDesk.cpp include/updraft/ui/HealthDesk.h src/HealthDesk.cpp include/updraft/ui/HelpDesk.h src/HelpDesk.cpp include/updraft/ui/RightsDesk.h src/RightsDesk.cpp include/updraft/ui/ProgramsDesk.h src/ProgramsDesk.cpp
          include/updraft/ui/SettingsDesk.h src/KnownHere.h src/KnownHere.cpp src/SettingsDesk.cpp include/updraft/ui/JoinForm.h src/JoinForm.cpp include/updraft/ui/AgentHelper.h src/AgentHelper.cpp include/updraft/ui/KeepUpdatedDesk.h src/KeepUpdatedDesk.cpp
          include/updraft/ui/ScriptsAhead.h src/ScriptsAhead.cpp
          include/updraft/ui/AgentWindow.h src/AgentWindow.cpp include/updraft/ui/AppLife.h src/AppLife.cpp src/MakesRoom.cpp include/updraft/ui/MakesRoom.h
          include/updraft/ui/RestartNotice.h src/RestartNotice.cpp include/updraft/ui/RestartController.h src/RestartController.cpp
          include/updraft/ui/MessageNotice.h src/MessageNotice.cpp include/updraft/ui/MessageController.h src/MessageController.cpp
          include/updraft/ui/DeskController.h src/DeskController.cpp include/updraft/ui/DeskConsent.h src/DeskConsent.cpp include/updraft/ui/DeskBanner.h src/DeskBanner.cpp include/updraft/ui/DeskBanners.h src/DeskBanners.cpp include/updraft/ui/StayOnTop.h ${_stay_on_top} include/updraft/ui/WindowPlatform.h src/WindowPlatform.cpp include/updraft/ui/QuitSignals.h src/QuitSignals.cpp
  PUBLIC_LIBS Updraft::desk Updraft::desk_net Updraft::desk_helper Updraft::client Updraft::io_qt Updraft::qt_convert Updraft::ui_style Updraft::quick_style Updraft::software_ui Updraft::settings_ui Updraft::settings Updraft::notify Updraft::manage Qt6::Widgets Qt6::Network
  PRIVATE_LIBS Updraft::certs ${_ui_private})
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(ui URI Updraft.Agent QML ${_qml} NEEDS quick_style software_ui settings_ui USES Updraft.Style Updraft.Software Updraft.Settings)
