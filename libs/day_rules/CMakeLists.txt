# Schedules in words ("every weekday at 9:00", docs/schedule-rules.md), and the days and times that come of them. It comes
# over the network and old systems compile it: no regular expressions, no locale, bounded work. Namespace updraft::fleet.
updraft_add_library(day_rules
  SOURCES src/DayRule.cpp src/MonthDays.cpp src/DayRuleParser.h src/DayRuleParser.cpp src/RuleTimes.cpp
  PUBLIC_LIBS Updraft::base)
