# Compliance rules: their schema, the typed language (docs/rule-language.md), the JSON form and the engine that checks a
# machine's facts. With them what rules speak of: package versions, tags, and the packages a fix may install. Namespace updraft::fleet.
updraft_add_library(rule_lang
  SOURCES src/RuleParser.cpp src/PackageFact.cpp src/RuleEngine.cpp src/Value.cpp src/Debian.cpp src/PackageVersion.cpp src/Parts.cpp src/Rpm.cpp src/RuleSchema.cpp src/Lexer.cpp src/Parser.cpp src/Printer.cpp src/RuleLanguage.cpp src/RuleCompletion.cpp src/Walker.cpp src/Packages.cpp src/MachineTags.cpp
  PUBLIC_LIBS Updraft::script_text Updraft::base Updraft::model)
