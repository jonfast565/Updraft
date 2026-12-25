#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet/UserMessage.h"

#include <optional>
#include <string>

// When a pushed script runs by itself: --at 03:00 [--on mon,fri] --until 2027-01-31, --every MINUTES --until DATE, or
// --at 2026-12-31T03:00 for once; with --name, and --catch-up MINUTES for machines that were off. All in the machines' own time.
class TimesOption {
public:
    static void add(updraft::base::CommandLine *p);      // without --until, which PackagesOption has
    static bool wanted(const updraft::base::CommandLine &p);
    static std::optional<updraft::fleet::TaskSchedule> read(const updraft::base::CommandLine &p, updraft::base::TimePoint now, std::string *why);
};

// --title and --text of push message, and --urgent.
class MessageOption {
public:
    static void add(updraft::base::CommandLine *p);
    static bool read(const updraft::base::CommandLine &p, updraft::fleet::UserMessage *out, std::string *why);
};
