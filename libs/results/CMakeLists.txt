# What a push came to on every machine: the rows, the groups of equal output, the table of values and the files to take
# away. Standard C++20 only, shared by the console and updraftctl; callers bring the server's answers.
updraft_add_library(results
  SOURCES src/PushKind.cpp src/Push.cpp src/Report.cpp src/RingCount.cpp src/Row.cpp src/Summary.cpp src/RefusalWords.cpp src/PlainText.cpp src/TextStore.cpp src/Groups.cpp src/IgnoreRules.cpp src/ValueTable.cpp src/LineDiff.cpp src/ResultFile.cpp src/FleetCsv.cpp src/Collector.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::rollout
  PRIVATE_LIBS Updraft::files)
