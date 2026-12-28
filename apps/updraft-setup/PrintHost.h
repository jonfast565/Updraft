// +--------------------------------------------------------------------------------------------------+
// | File:        PrintHost.h                                                                         |
// | Description: Silent runs: details on stdout as before, plus a progress bar on stderr when it is  |
// |              a terminal.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ConsoleProgress.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/OpProgress.h"

#include <functional>
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QtQml/qqmlregistration.h>
#endif

using namespace updraft;
using namespace uds;

// Silent runs: details on stdout as before, plus a progress bar on stderr when it is a terminal.
struct PrintHost : uds::Host
{
    base::ConsoleProgress& bar;
    uds::OpProgress p;
    std::string verb;
    bool verbose = false;                                  // --verbose: every step too, as in the --log file
    std::function<std::string(const std::string&)> redact; // masks the license key

    PrintHost(base::ConsoleProgress& b, std::string v, bool verb_, std::function<std::string(const std::string&)> r)
        : bar(b),
          verb(std::move(v)),
          verbose(verb_),
          redact(std::move(r))
    {}

    void detail(const std::string& l) override { bar.note(redact(l)); }

    void progress(int i, int n, const std::string& d) override;

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        p.step(done, total, item);
        show();
    }

    void show()
    {
        const std::string item = p.item();

        bar.update(p.fraction(), verb + ": step " + std::to_string(p.index() + 1) + " of " + std::to_string(p.count()) +
                                     (item.empty() ? std::string() : " · " + item));
    }
};
