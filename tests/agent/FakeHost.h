// +--------------------------------------------------------------------------------------------------+
// | File:        FakeHost.h                                                                          |
// | Description: Records every call; a VM gets the MAC it asked for unless `mac` says otherwise.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/VmCreate.h"
#include "updraft/agent/VmCreated.h"
#include "updraft/agent/VmHost.h"
#include "updraft/agent/VmOther.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

// Records every call; a VM gets the MAC it asked for unless `mac` says otherwise.
class FakeHost : public VmHost
{
public:
    std::vector<std::string> calls;
    std::string mac;
    std::string createCode;
    std::string startError;
    std::string suspendError;
    std::string removeError;
    bool unfinished = false;
    std::vector<VmCreate> made;
    std::string format;
    std::vector<VmOther> there;

    std::optional<std::vector<VmOther>> others(std::string*) override { return there; }

    std::string diskFormat() const override { return format; }

    VmCreated create(const VmCreate& c) override;

    std::string start(const std::string& id) override
    {
        calls.push_back("start " + id);
        return startError;
    }

    std::string stop(const std::string& id) override
    {
        calls.push_back("stop " + id);
        return {};
    }

    std::string suspend(const std::string& id) override
    {
        calls.push_back("suspend " + id);
        return suspendError;
    }

    std::string resume(const std::string& id) override
    {
        calls.push_back("resume " + id);
        return {};
    }

    std::string remove(const std::string& id) override
    {
        calls.push_back("delete " + id);
        return removeError;
    }
};
