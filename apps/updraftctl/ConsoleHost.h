// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleHost.h                                                                       |
// | Description: Details on stdout as before; on a terminal also a progress bar on stderr (see       |
// |              ConsoleProgress).                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ConsoleProgress.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/OpProgress.h"

#include <cstdio>
#include <cstdlib>

using namespace updraft;

// Details on stdout as before; on a terminal also a progress bar on stderr (see ConsoleProgress).
struct ConsoleHost : uds::Host
{
    base::ConsoleProgress bar;
    uds::OpProgress p;

    void detail(const std::string& line) override;

    void progress(int i, int n, const std::string& d) override;

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        p.step(done, total, item);
        show();
    }

    void show()
    {
        bar.update(p.fraction(), "step " + std::to_string(p.index() + 1) + " of " + std::to_string(p.count()) + " · " +
                                     (p.item().empty() ? p.detail() : p.item()));
    }
};
