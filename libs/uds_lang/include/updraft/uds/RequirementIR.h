// +--------------------------------------------------------------------------------------------------+
// | File:        RequirementIR.h                                                                     |
// | Description: `Requires KIND ...`: checked before the first op; an unmet one stops the install    |
// |              (or, for a runtime with /installer, runs that installer first).                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// `Requires KIND ...`: checked before the first op; an unmet one stops the install (or, for a runtime with /installer,
// runs that installer first).
struct UPDRAFT_UDS_LANG_EXPORT RequirementIR
{
    std::string kind; // os | desktop | diskspace | memory | runtime | command | check
    std::vector<std::string>
        args;              // os: "windows>=10.0.19041"... (any of); diskspace, memory: bytes; runtime: name [version];
                           // command: name [version]; check: function name
    std::string dir;       // diskspace /dir (script text, expanded at run time; default $INSTDIR)
    std::string installer; // runtime /installer: payload-relative path
    std::string installerArgs; // runtime /args
    std::string detect;        // runtime/command /detect: command whose output holds the version
    std::string section;       // /section: only for this part; without it the rest still installs
    int file = -1;
    int line = 0;
};

} // namespace updraft::uds
