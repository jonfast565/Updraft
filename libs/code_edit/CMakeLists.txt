# The text editor of the console's scripts and of updraft-ide: line numbers, find and replace, colours, completion and
# marked problems. What a language looks like comes from a CodeLanguage. ScriptPad.qml (module Updraft.Code) is the
# control.
updraft_add_library(code_edit MOC
  SOURCES include/updraft/code_edit/CodeLanguage.h include/updraft/code_edit/ScriptLanguage.h src/ScriptLanguage.cpp include/updraft/code_edit/ScriptHighlighter.h include/updraft/code_edit/ScriptLineData.h src/ScriptHighlighter.cpp src/ScriptLineData.cpp
          include/updraft/code_edit/ScriptEditing.h src/ScriptEditing.cpp include/updraft/code_edit/ScriptText.h src/ScriptText.cpp
          include/updraft/code_edit/LineNumbers.h include/updraft/code_edit/ProblemMarks.h include/updraft/code_edit/ScriptDocument.h src/LineNumbers.cpp src/ProblemMarks.cpp src/ScriptDocument.cpp include/updraft/code_edit/OpenDocuments.h src/OpenDocuments.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::ui_style Updraft::quick_style Qt6::Quick)
file(GLOB _qml RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml")
updraft_add_qml(code_edit URI Updraft.Code QML ${_qml} NEEDS quick_style)
