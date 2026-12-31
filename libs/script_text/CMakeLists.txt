# The text of scripts: which languages there are, their colours, templates and what a look at the text finds wrong. It runs
# nothing. Namespace updraft::fleet.
updraft_add_library(script_text
  SOURCES src/Def.cpp src/ScriptLanguages.cpp src/ScriptPrograms.cpp src/Line.cpp src/ScriptLexState.cpp src/ScriptLexer.cpp src/Checker.cpp src/ScriptLint.cpp src/ScriptSyntax.cpp src/ScriptTemplate.cpp
  PUBLIC_LIBS Updraft::base)
