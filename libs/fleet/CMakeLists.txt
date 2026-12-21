updraft_add_library(fleet
  SOURCES src/Presence.cpp src/ComplianceRule.cpp src/RuleEngine.cpp src/RuleSchema.cpp src/RuleLanguage.cpp src/RuleCompletion.cpp src/Command.cpp src/CommandSigner.cpp src/CommandBuilder.cpp src/Netboot.cpp src/Packages.cpp src/Vms.cpp src/Removed.cpp src/AuditRecord.cpp
          src/CommandEnvelope.cpp src/CommandKeys.cpp src/CommandReview.cpp
  PUBLIC_LIBS Updraft::base)
