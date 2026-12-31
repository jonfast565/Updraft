// +--------------------------------------------------------------------------------------------------+
// | File:        TelemetryFakeTarget.h                                                               |
// | Description: A command target for the telemetry tests that writes down every call made on it.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHost.h"

using namespace updraft;
using namespace updraft::agent;

class TelemetryFakeTarget : public CommandHost
{
public:
    std::vector<std::string> calls;
    std::string deferral;
    bool ok = true;

    void checkNow() override { calls.push_back("check"); }

    void setPaused(bool p) override { calls.push_back(p ? "pause" : "resume"); }

    std::string deferralReason() const override { return deferral; }

    std::vector<std::string> productNames() const override { return { "app" }; }

    void acceptLicense(const std::string& p, const std::string& l) override
    {
        calls.push_back("licence " + p + " " + l);
    }

    bool install(const std::string& p, const std::string& v, const std::string&) override
    {
        calls.push_back("install " + p + " " + v);
        return ok;
    }

    bool rollback(const std::string& p, const std::string& v, const std::string&) override
    {
        calls.push_back("rollback " + p + " " + v);
        return ok;
    }

    std::string offerRefusal(const std::string&) const override { return "no-product"; }

    bool installLater(const CommandOrder&) override { return false; }

    std::string uninstall(const std::string&, const std::string&, bool*) override { return "no-product"; }
};
