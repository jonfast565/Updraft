# What the desktop apps share below their windows: vector line icons drawn with QPainter (no Qt Svg dependency), the brand
# marks, palette-aware semantic colours, the tray menu and notifications.
updraft_add_library(ui_style
  SOURCES include/updraft/ui_style/Icons.h include/updraft/ui_style/Theme.h
          include/updraft/ui_style/TraySink.h include/updraft/ui_style/Notifier.h
          include/updraft/ui_style/BackgroundJob.h src/BackgroundJob.cpp
          src/Icons.cpp src/Theme.cpp src/TraySink.cpp include/updraft/ui_style/TrayMenu.h src/TrayMenu.cpp src/Notifier.cpp
          include/updraft/ui_style/ComputerWords.h src/ComputerWords.cpp
  PUBLIC_LIBS Updraft::notify Qt6::Widgets)
