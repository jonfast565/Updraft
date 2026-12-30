# What the desktop apps share below their windows: vector line icons drawn with QPainter (no Qt Svg dependency), the brand
# marks, palette-aware semantic colours, the tray menu and notifications.
set(_tray_clicks)
set(_ui_style_private)
set(_opened_again src/OpenedAgain.cpp)
if(APPLE)
  set(_tray_clicks src/TrayClicksMac.h src/TrayClicksMac.mm)
  set(_opened_again src/OpenedAgainMac.mm)
  set_source_files_properties(src/TrayClicksMac.mm src/OpenedAgainMac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  set(_ui_style_private "-framework AppKit" "-framework ApplicationServices")
endif()
updraft_add_library(ui_style MOC
  SOURCES include/updraft/ui_style/Icons.h include/updraft/ui_style/Theme.h
          include/updraft/ui_style/TraySink.h include/updraft/ui_style/Notification.h include/updraft/ui_style/NotificationCategory.h include/updraft/ui_style/NotificationSink.h include/updraft/ui_style/Notifier.h
          include/updraft/ui_style/BackgroundJob.h src/BackgroundJob.cpp include/updraft/ui_style/Working.h src/Working.cpp
          src/GlyphEngine.cpp src/Icons.cpp src/Shape.cpp src/Theme.cpp src/TraySink.cpp include/updraft/ui_style/TrayMenu.h src/TrayMenu.cpp src/Notifier.cpp
          include/updraft/ui_style/ComputerWords.h src/ComputerWords.cpp ${_tray_clicks}
          include/updraft/ui_style/DockIcon.h src/DockIcon.cpp include/updraft/ui_style/OpenedAgain.h ${_opened_again}
  PRIVATE_LIBS ${_ui_style_private}
  PUBLIC_LIBS Updraft::notify Qt6::Widgets)
