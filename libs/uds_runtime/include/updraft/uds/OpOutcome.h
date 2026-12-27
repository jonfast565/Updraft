// +--------------------------------------------------------------------------------------------------+
// | File:        OpOutcome.h                                                                         |
// | Description: How one script operation ended: success, an error, a jump to a label or an injected |
// |              crash.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>

namespace updraft::uds
{

struct OpOutcome
{
    bool ok = true;
    std::string error;
    int jump = -1;      // index of the label argument to jump to (-1 = fall through)
    bool crash = false; // injected crash: stop without rollback

    static OpOutcome fail(std::string m)
    {
        OpOutcome o;
        o.ok = false;
        o.error = std::move(m);
        return o;
    }

    static OpOutcome fail(const char* m) { return fail(std::string(m)); }

    static OpOutcome jumpTo(int arg)
    {
        OpOutcome o;
        o.jump = arg;
        return o;
    }
};

} // namespace updraft::uds
