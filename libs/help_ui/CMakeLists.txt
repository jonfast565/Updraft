# The help as people see it: the system's own viewer where the program came with a book for it (Apple's Help Book, Windows' .chm), and otherwise a
# window of ours (QML module Updraft.Help). The articles (help/) are compiled in.
set(_native src/SystemHelp.cpp)
set(_private "")
if(APPLE)
  set(_native src/SystemHelpMac.mm)
  set(_private "-framework AppKit")
elseif(WIN32)
  set(_native src/SystemHelpWindows.cpp)
endif()
updraft_add_library(help_ui MOC
  SOURCES include/updraft/help_ui/HelpDesk.h src/HelpDesk.cpp include/updraft/help_ui/HelpFiles.h src/HelpFiles.cpp include/updraft/help_ui/HelpViewer.h src/HelpViewer.cpp
          include/updraft/help_ui/HelpWindow.h src/HelpWindow.cpp include/updraft/help_ui/SystemHelp.h ${_native}
  PUBLIC_LIBS Updraft::help Updraft::quick_style Qt6::Quick
  PRIVATE_LIBS Updraft::ui_style ${_private})
file(GLOB _files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/help/*.md" "${PROJECT_SOURCE_DIR}/help/contents.txt" "${PROJECT_SOURCE_DIR}/help/pictures/*.png")
qt_add_resources(updraft_help_ui help_files PREFIX /updraft/help BASE "${PROJECT_SOURCE_DIR}/help" FILES ${_files})
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(help_ui URI Updraft.Help QML ${_qml} NEEDS quick_style USES Updraft.Style)
