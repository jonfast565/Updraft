updraft_add_library(uds_lang STATIC_TWIN
  SOURCES src/Diagnostic.cpp src/Instr.cpp src/Program.cpp src/ProgramJson.cpp src/Field.cpp src/CommandLine.cpp src/Strings.cpp src/SystemFolders.cpp src/Lexer.cpp src/IncludePath.cpp src/PreprocessResult.cpp src/Preprocessor.cpp src/Processor.cpp src/Str.cpp src/OpTable.cpp src/Compiler.cpp src/compile/LineReader.cpp src/compile/RequirementReader.cpp src/compile/ActivationReader.cpp src/compile/PageReader.cpp src/compile/HeaderReader.cpp src/compile/ConditionReader.cpp src/compile/CodeBlock.cpp src/compile/FlowReader.cpp src/compile/CommandReader.cpp src/compile/ReadOnlyCheck.cpp src/CorpusTap.cpp src/Names.cpp src/Patterns.cpp src/Target.cpp
          src/CorpusRecorder.cpp src/CorpusRecorder.h src/PayloadDisk.cpp src/PayloadFiles.cpp src/PayloadDisk.h src/PayloadFiles.h src/ScriptText.h src/ScriptWords.cpp src/Completion.cpp src/Outline.cpp src/FormSource.cpp src/form/FormLines.cpp src/form/FormLines.h src/form/FormReader.cpp src/form/FormReader.h src/form/FormText.cpp src/form/FormText.h src/form/LineDraft.h src/form/PageChanges.cpp src/form/PageChanges.h src/form/RequirementChanges.cpp src/form/RequirementChanges.h src/form/ScriptLine.cpp src/form/ScriptLine.h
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
