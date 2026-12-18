# Shared look for the Updraft GUIs (main window, tray menu, setup wizard): vector line icons drawn with QPainter (no
# Qt Svg dependency), the brand mark, wizard artwork, palette-aware semantic colours and status badges.
updraft_add_library(ui_style
  SOURCES include/updraft/ui_style/Icons.h include/updraft/ui_style/Theme.h src/Icons.cpp src/Theme.cpp
  PUBLIC_LIBS Qt6::Widgets)
