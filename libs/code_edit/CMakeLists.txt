# The text editor of the console's scripts and of updraft-ide: line numbers, find and replace, colours, completion and
# marked problems. What a language looks like comes from a CodeLanguage.
updraft_add_library(code_edit
  SOURCES include/updraft/code_edit/CodeLanguage.h src/CodeLanguage.cpp include/updraft/code_edit/ScriptHighlighter.h src/ScriptHighlighter.cpp
          include/updraft/code_edit/ScriptEditing.h src/ScriptEditing.cpp include/updraft/code_edit/ScriptEdit.h src/ScriptEdit.cpp include/updraft/code_edit/ScriptText.h src/ScriptText.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::ui_style Qt6::Widgets)
