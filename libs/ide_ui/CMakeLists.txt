# The installer script IDE: script, wizard pages and requirements as forms, problems, preview and build. Models and QML (module
# Updraft.Ide), shown by updraft-ide and by the fleet console in a window of its own.
set(_classes BuildForm FieldForm FileAsk IdeDesk IdeTabs IdeText IdeWindow NeedRow NeedsForm PagesDesk ScriptBuild UdsLanguage)
set(_sources)
foreach(class IN LISTS _classes)
  list(APPEND _sources include/updraft/ide_ui/${class}.h src/${class}.cpp)
endforeach()
updraft_add_library(ide_ui
  SOURCES ${_sources}
  PUBLIC_LIBS Updraft::code_edit Updraft::uds_lang Updraft::uds_runtime Updraft::setup Updraft::ui_style Updraft::quick_style Qt6::Quick
  PRIVATE_LIBS Updraft::package Updraft::packager Updraft::setup_ui Qt6::Widgets)   # Widgets: the system's file dialogs
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(ide_ui URI Updraft.Ide QML ${_qml} NEEDS quick_style code_edit setup_ui USES Updraft.Code Updraft.Setup)
