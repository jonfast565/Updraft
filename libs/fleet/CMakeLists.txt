updraft_add_library(fleet
  SOURCES src/Presence.cpp src/ComplianceRule.cpp src/RuleEngine.cpp src/RuleSchema.cpp src/RuleLanguage.cpp src/RuleCompletion.cpp src/Command.cpp src/CommandSigner.cpp src/CommandBuilder.cpp
  PUBLIC_LIBS Updraft::core Qt6::Core)
