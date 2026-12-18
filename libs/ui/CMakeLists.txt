updraft_add_library(ui
  SOURCES include/updraft/ui/MainWindow.h include/updraft/ui/TrayController.h src/MainWindow.cpp src/TrayController.cpp
  PUBLIC_LIBS Updraft::client Updraft::ui_style Qt6::Widgets)
