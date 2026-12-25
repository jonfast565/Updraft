updraft_add_library(fleet
  SOURCES src/Presence.cpp src/ComplianceRule.cpp src/RuleEngine.cpp src/PackageVersion.cpp src/RuleSchema.cpp src/RuleLanguage.cpp src/RuleCompletion.cpp src/Command.cpp src/Collect.cpp include/updraft/fleet/Collect.h src/CommandSigner.cpp src/CommandBuilder.cpp src/Netboot.cpp src/ProfilesFile.cpp src/Packages.cpp src/Vms.cpp src/VmsFile.cpp src/Removed.cpp src/AuditRecord.cpp src/MachineTags.cpp src/MachineCategories.cpp src/SmartGroups.cpp src/MachineSelector.cpp src/Wake.cpp src/WakePlan.cpp src/UserMessage.cpp src/AccountChange.cpp include/updraft/fleet/AccountChange.h src/TaskSchedule.cpp src/TaskBook.cpp src/RuleException.cpp src/AlertSettings.cpp src/ChangeWords.cpp
          src/CommandEnvelope.cpp src/Signers.cpp src/SealedScript.cpp include/updraft/fleet/SealedScript.h include/updraft/fleet/SigningMode.h src/SigningMode.cpp src/CommandReview.cpp
          src/Keys.cpp src/Macro.cpp src/DesktopGrant.cpp src/DeskEnding.cpp src/NewSession.cpp src/NewCopies.cpp
          src/ScriptLanguages.cpp src/ScriptPrograms.cpp src/ScriptLexer.cpp src/ScriptLint.cpp src/ScriptSyntax.cpp src/ScriptTemplates.cpp
  PUBLIC_LIBS Updraft::base Updraft::model)
