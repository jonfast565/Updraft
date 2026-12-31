// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptHost.h                                                                        |
// | Description: Passes the output, progress and cancelling of a removal script on to the one who    |
// |              asked for the removal.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Removal.h"
#include "updraft/uds/Host.h"

namespace updraft::agent
{

struct ScriptHost : uds::Host
{
    ScriptHost(const Removal::Host& h, const std::atomic<bool>* c)
        : to(h),
          cancel(c)
    {}

    void detail(const std::string& l) override
    {
        if (to.line)
        {
            to.line(l);
        }
    }

    void progress(int i, int n, const std::string& d) override
    {
        if (to.progress)
        {
            to.progress(i, n, d);
        }
    }

    bool cancelled() override { return cancel && cancel->load(); }

    const Removal::Host& to;
    const std::atomic<bool>* cancel;
};

} // namespace updraft::agent
