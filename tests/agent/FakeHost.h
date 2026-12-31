// +--------------------------------------------------------------------------------------------------+
// | File:        FakeHost.h                                                                          |
// | Description: Records every call; a VM gets the MAC it asked for unless `mac` says otherwise.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmOther.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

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
    bool likeUtm = false; // a VM it saved to disk looks stopped
    bool volumes = false; // its images are the ones of a Proxmox server

    std::optional<std::vector<VmOther>> others(std::string*) override { return there; }

    std::string diskFormat() const override { return format; }

    bool savedLooksStopped() const override { return likeUtm; }

    std::string imageRefusal(const VmSettings::Image& image) const override
    {
        return volumes ? ProxmoxHost({}, {}).imageRefusal(image) : VmHost::imageRefusal(image);
    }

    std::string imageOf(const VmSettings::Image& image) const override
    {
        return volumes ? ProxmoxHost({}, {}).imageOf(image) : VmHost::imageOf(image);
    }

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
