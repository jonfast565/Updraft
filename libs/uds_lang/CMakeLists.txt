updraft_add_library(uds_lang STATIC_TWIN
  SOURCES src/Diagnostic.cpp src/Program.cpp src/Strings.cpp src/Lexer.cpp src/Preprocessor.cpp src/OpTable.cpp src/Compiler.cpp
  PUBLIC_LIBS Updraft::core Qt6::Core)
