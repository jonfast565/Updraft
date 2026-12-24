set(_ui_private)
if(APPLE)
  list(APPEND _ui_private "-framework ApplicationServices" "-framework AppKit")   # DockPolicy, StayOnTop
  set(_stay_on_top src/StayOnTopMac.mm)
else()
  set(_stay_on_top src/StayOnTop.cpp)
endif()
updraft_add_library(ui
  SOURCES include/updraft/ui/MainWindow.h include/updraft/ui/WorkPanel.h include/updraft/ui/TrayController.h include/updraft/ui/DockPolicy.h
          include/updraft/ui/QtAgentClient.h include/updraft/ui/SingleInstance.h
          include/updraft/ui/ProductView.h src/ProductView.cpp include/updraft/ui/WhatsNewCard.h src/WhatsNewCard.cpp
          include/updraft/ui/JobLog.h src/JobLog.cpp include/updraft/ui/HistoryView.h src/HistoryView.cpp
          include/updraft/ui/UpdateForms.h src/UpdateForms.cpp include/updraft/ui/AboutComputer.h src/AboutComputer.cpp
          include/updraft/ui/AppLife.h src/AppLife.cpp
          src/MainWindow.cpp src/WorkPanel.cpp src/TrayController.cpp src/DockPolicy.cpp src/QtAgentClient.cpp src/SingleInstance.cpp
          include/updraft/ui/RestartNotice.h src/RestartNotice.cpp include/updraft/ui/RestartController.h src/RestartController.cpp
          include/updraft/ui/DeskController.h src/DeskController.cpp include/updraft/ui/DeskConsent.h src/DeskConsent.cpp include/updraft/ui/DeskBanner.h src/DeskBanner.cpp include/updraft/ui/DeskBanners.h src/DeskBanners.cpp include/updraft/ui/StayOnTop.h ${_stay_on_top} include/updraft/ui/QuitSignals.h src/QuitSignals.cpp
  PUBLIC_LIBS Updraft::desk Updraft::desk_net Updraft::client Updraft::io_qt Updraft::qt_convert Updraft::ui_style Updraft::notify Qt6::Widgets Qt6::Network
  PRIVATE_LIBS ${_ui_private})
