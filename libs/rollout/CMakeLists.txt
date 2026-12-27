# Staged rollouts: the plan document, who is in each ring, and the state machine that says what may happen next.
# Standard C++20 only, and no I/O: callers bring the plan's text, the server's answers and the time.
updraft_add_library(rollout
  SOURCES src/Check.cpp src/Plan.cpp src/RingTarget.cpp src/PlanCodec.cpp src/Reader.cpp src/Writer.cpp src/Inventory.cpp src/Members.cpp src/Evidence.cpp src/Judge.cpp src/RingState.cpp src/Verdict.cpp
  PUBLIC_LIBS Updraft::base Updraft::model Updraft::fleet)
