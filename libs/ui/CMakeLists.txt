set(_ui_private)
if(APPLE)
  list(APPEND _ui_private "-framework ApplicationServices")   # DockPolicy
endif()
updraft_add_library(ui
  SOURCES include/updraft/ui/MainWindow.h include/updraft/ui/TrayController.h include/updraft/ui/DockPolicy.h
          include/updraft/ui/QtAgentClient.h
          src/MainWindow.cpp src/TrayController.cpp src/DockPolicy.cpp src/QtAgentClient.cpp
  PUBLIC_LIBS Updraft::client Updraft::io_qt Updraft::qt_convert Updraft::ui_style Updraft::notify Qt6::Widgets
  PRIVATE_LIBS ${_ui_private})
