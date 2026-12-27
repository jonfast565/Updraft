// +--------------------------------------------------------------------------------------------------+
// | File:        FileFetcherFakeTarget.h                                                             |
// | Description: The agent as the file fetching tests see it: refuses a download or notes that one   |
// |              started.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandTarget.h"

#include <cmath>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

class FileFetcherFakeTarget : public CommandTarget
{
public:
    std::string refusal = "downloads-off";
    bool started = false;

    void checkNow() override {}

    void setPaused(bool) override {}

    std::string deferralReason() const override { return {}; }

    std::vector<std::string> productNames() const override { return {}; }

    void acceptLicense(const std::string&, const std::string&) override {}

    bool install(const std::string&, const std::string&) override { return false; }

    bool rollback(const std::string&, const std::string&) override { return false; }

    std::string fetchRefusal(const fleet::Fetch&) const override { return refusal; }

    bool startFetch(const fleet::Command&) override { return started = true; }

    bool fetchWaits(const std::string&) const override { return waits; }

    bool waits = false;
};
