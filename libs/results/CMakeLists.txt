# What a push came to on every machine: the rows, the groups of equal output, the table of values and the files to take
# away. Standard C++20 only, shared by the console and updraftctl; callers bring the server's answers.
updraft_add_library(results
  SOURCES src/PushKinds.cpp src/Report.cpp src/RefusalWords.cpp src/TextStore.cpp src/Groups.cpp src/ValueTable.cpp src/LineDiff.cpp src/ResultFile.cpp src/FleetCsv.cpp src/Collector.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::rollout)
