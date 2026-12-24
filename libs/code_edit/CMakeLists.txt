# The text editor of the console's scripts and of updraft-ide: line numbers, find and replace, colours, completion and
# marked problems. What a language looks like comes from a CodeLanguage. ScriptPad.qml (module Updraft.Code) is the one of the
# Qt Quick windows, ScriptEdit the widget of the console's old window.
updraft_add_library(code_edit
  SOURCES include/updraft/code_edit/CodeLanguage.h src/CodeLanguage.cpp include/updraft/code_edit/ScriptHighlighter.h src/ScriptHighlighter.cpp
          include/updraft/code_edit/ScriptEditing.h src/ScriptEditing.cpp include/updraft/code_edit/ScriptEdit.h src/ScriptEdit.cpp include/updraft/code_edit/ScriptText.h src/ScriptText.cpp
          include/updraft/code_edit/ScriptDocument.h src/ScriptDocument.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::ui_style Updraft::quick_style Qt6::Widgets Qt6::Quick)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(code_edit URI Updraft.Code QML ${_qml} NEEDS quick_style)
