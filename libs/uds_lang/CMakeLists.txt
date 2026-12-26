updraft_add_library(uds_lang STATIC_TWIN
  SOURCES src/Diagnostic.cpp src/Program.cpp src/Field.cpp src/Strings.cpp src/SystemFolders.cpp src/Lexer.cpp src/Preprocessor.cpp src/OpTable.cpp src/Compiler.cpp
          src/CorpusRecorder.cpp src/CorpusRecorder.h src/Payload.cpp src/Payload.h src/ScriptText.h src/ScriptWords.cpp src/Completion.cpp src/FormSource.cpp
  PUBLIC_LIBS Updraft::base)

# Records every compile for tests/uds/tst_uds_corpus (see src/CorpusRecorder.h); never on in a release build.
option(UPDRAFT_UDS_CORPUS_RECORD "Let UPDRAFT_UDS_CORPUS record every uds compile" OFF)
if(UPDRAFT_UDS_CORPUS_RECORD)
  foreach(t updraft_uds_lang updraft_uds_lang_static)
    if(TARGET ${t})
      target_compile_definitions(${t} PRIVATE UPDRAFT_UDS_CORPUS_RECORD)
    endif()
  endforeach()
endif()
