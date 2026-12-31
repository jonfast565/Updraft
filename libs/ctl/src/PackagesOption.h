// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesOption.h                                                                    |
// | Description: --install NAME[=VERSION] ...                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/rule_lang/Packages.h"

#include <string>

// --install NAME[=VERSION] ... | --remove NAME ... | --refresh | --upgrade | --update NAME ... | --system-update
// | --force-update KB ... | (--hold-update KB ... | --hold-updates) --until DAY | --release-update KB ... |
// --release-updates: the packages operation of a push or of a staged rollout.
class PackagesOption
{
public:
    static constexpr const char* kUsage =
        "(--install NAME[=VERSION] ... | --remove NAME ... | --update NAME ... | --upgrade | --system-update | --force-update KB ... | (--hold-update KB ... | --hold-updates) --until YYYY-MM-DD | --release-update KB ... | --release-updates | --refresh)";
    static void add(updraft::base::CommandLine* p, const std::string& before = {}); // `before`: starts each help text
    static bool given(const updraft::base::CommandLine& p);
    static bool read(const updraft::base::CommandLine& p, updraft::fleet::Packages* out, std::string* why);
};
