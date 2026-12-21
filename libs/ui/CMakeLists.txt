set(_ui_private)
if(APPLE)
  list(APPEND _ui_private "-framework ApplicationServices")   # DockPolicy
endif()
updraft_add_library(ui
  SOURCES include/updraft/ui/MainWindow.h include/updraft/ui/WorkPanel.h include/updraft/ui/TrayController.h include/updraft/ui/DockPolicy.h
          include/updraft/ui/QtAgentClient.h include/updraft/ui/SingleInstance.h
          src/MainWindow.cpp src/WorkPanel.cpp src/TrayController.cpp src/DockPolicy.cpp src/QtAgentClient.cpp src/SingleInstance.cpp
  PUBLIC_LIBS Updraft::client Updraft::io_qt Updraft::qt_convert Updraft::ui_style Updraft::notify Qt6::Widgets Qt6::Network
  PRIVATE_LIBS ${_ui_private})
