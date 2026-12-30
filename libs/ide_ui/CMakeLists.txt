# The installer script IDE: script, wizard pages and requirements as forms, problems, preview and build. Models and QML (module
# Updraft.Ide), shown by updraft-ide and by the fleet console in a window of its own.
set(_sources)
list(APPEND _sources
  include/updraft/ide_ui/BuildForm.h src/BuildForm.cpp
  include/updraft/ide_ui/FieldForm.h src/FieldForm.cpp
  include/updraft/ide_ui/FileAsk.h src/FileAsk.cpp
  include/updraft/ide_ui/IdeDesk.h src/IdeDesk.cpp
  include/updraft/ide_ui/IdeTabs.h src/IdeTabs.cpp
  include/updraft/ide_ui/IdeText.h src/IdeText.cpp
  include/updraft/ide_ui/IdeWindow.h src/IdeWindow.cpp
  include/updraft/ide_ui/NeedRow.h src/NeedRow.cpp
  include/updraft/ide_ui/NeedsForm.h src/NeedsForm.cpp
  include/updraft/ide_ui/PagesDesk.h src/PagesDesk.cpp
  include/updraft/ide_ui/ScriptBuild.h src/ScriptBuild.cpp
  include/updraft/ide_ui/UdsLanguage.h src/LineColours.cpp src/UdsLanguage.cpp)
updraft_add_library(ide_ui MOC
  SOURCES ${_sources}
  PUBLIC_LIBS Updraft::code_edit Updraft::uds_lang Updraft::uds_runtime Updraft::setup Updraft::ui_style Updraft::quick_style Qt6::Quick
  PRIVATE_LIBS Updraft::package Updraft::packager Updraft::setup_ui Qt6::Widgets)   # Widgets: the system's file dialogs
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(ide_ui URI Updraft.Ide QML ${_qml} NEEDS quick_style code_edit setup_ui USES Updraft.Code Updraft.Setup)
