// +--------------------------------------------------------------------------------------------------+
// | File:        UdsRuntraceRecordingHost.h                                                          |
// | Description: Writes everything a run tells its host as text lines.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/ListOps.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/TraceEvent.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace updraft;

// Writes everything a run tells its host as text lines.
class UdsRuntraceRecordingHost : public uds::Host
{
public:
    std::vector<std::string> lines;

    bool wantsTrace() const override { return true; }

    void trace(const uds::TraceEvent& e) override;

    void detail(const std::string& line) override { ::updraft::test::ListOps::append(lines, { "D " + line }); }

    void progress(int i, int n, const std::string& d) override;

    std::string messageBox(const std::string& type, const std::string& text, const std::string& sd) override
    {
        ::updraft::test::ListOps::append(lines, { "M " + type + ' ' + text + ' ' + sd });
        return sd;
    }
};
