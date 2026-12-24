# Shared look for the Updraft GUIs (main window, tray menu, setup wizard): vector line icons drawn with QPainter (no
# Qt Svg dependency), the brand mark, wizard artwork, palette-aware semantic colours and status badges.
updraft_add_library(ui_style
  SOURCES include/updraft/ui_style/Icons.h include/updraft/ui_style/Theme.h
          include/updraft/ui_style/TraySink.h include/updraft/ui_style/NotificationPrefs.h include/updraft/ui_style/Notifier.h
          include/updraft/ui_style/InfoBubble.h src/InfoBubble.cpp include/updraft/ui_style/BackgroundJob.h src/BackgroundJob.cpp
          src/Icons.cpp src/Layouts.cpp include/updraft/ui_style/Layouts.h src/Theme.cpp src/TraySink.cpp src/NotificationPrefs.cpp src/Notifier.cpp
  PUBLIC_LIBS Updraft::notify Qt6::Widgets)
