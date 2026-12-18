updraft_add_library(fleet
  SOURCES src/Presence.cpp src/ComplianceRule.cpp src/RuleEngine.cpp src/Command.cpp src/CommandSigner.cpp src/CommandBuilder.cpp
  PUBLIC_LIBS Updraft::core Qt6::Core)
