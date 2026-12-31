// +--------------------------------------------------------------------------------------------------+
// | File:        PostureFact.h                                                                       |
// | Description: One answer: a value ("on", "off", "yes", "no", a count), or null with a short code  |
// |              saying why there is none.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/machine_facts/Export.h"

#include <string>

namespace updraft::agent
{

// One answer: a value ("on", "off", "yes", "no", a count), or null with a short code saying why there is none.
struct UPDRAFT_MACHINE_FACTS_EXPORT PostureFact
{
    base::Json value;
    std::string
        // permission, timeout, no-tool, failed, output, unsupported, in-progress, custom, rules, stale or stopped
        reason;

    bool known() const { return !value.isNull(); }

    static PostureFact of(base::Json v) { return { std::move(v), {} }; }

    static PostureFact onOff(bool on) { return of(on ? "on" : "off"); }

    static PostureFact yesNo(bool yes) { return of(yes ? "yes" : "no"); }

    static PostureFact unknown(std::string why) { return { {}, std::move(why) }; }
};

} // namespace updraft::agent
