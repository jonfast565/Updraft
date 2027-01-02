// +--------------------------------------------------------------------------------------------------+
// | File:        Proxmox.h                                                                           |
// | Description: Proxmox: keeps each VM's description and state, and answers a change with a task    |
// |              that takes one look to end.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/ProxmoxHost.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

// Proxmox: keeps each VM's description and state, and answers a change with a task that takes one look to end.
struct Proxmox
{
    using Fields = std::map<std::string, std::string>;

    static VmSettings::Proxmox server()
    {
        return { "https://pve.lab:8006", "pve", "local-lvm", "updraft", "", "agent@pve!updraft=0-secret" };
    }

    std::vector<std::string> calls;
    std::map<int, Fields> vms;
    std::map<int, Fields> states;
    std::map<int, std::vector<std::pair<std::string, bool>>> shots; // name, and whether the memory is in it
    std::map<int, std::pair<std::string, std::string>> written;     // file and content, by way of the guest agent
    bool guestAnswers = true;
    bool canSnapshot = true;
    std::string avail = "500000000000";
    std::string machine = "q35";
    std::string exit = "OK";
    std::string failing;
    std::string node = "pve";
    int next = 105;
    int polls = 0;
    int lost = 0;
    int pauses = 0;
    bool answerLost = false;
    bool leaving = false;
    ProxmoxHost host
    {
        server(),
        [this](const std::string& m, const std::string& p, const ProxmoxApi::Form& f)
        {
            return run(m, p, f);
        },
        [this]
        {
            return leaving;
        },
        [this](int)
        {
            ++pauses;
        }
    };

    static ProxmoxApi::Answer ok(base::Json data)
    {
        return { 200, base::Json().set("data", std::move(data)).dump(), {} };
    }

    static base::Json object(const Fields& f);

    ProxmoxApi::Answer task()
    {
        polls = 0;
        return answerLost ? ProxmoxApi::Answer{ 0, {}, "timed out" }
                          : ok("UPID:" + node + ":0001:0002:qmtask:105:agent@pve!updraft:");
    }

    void add(int vmid, const Fields& f);

    // The cluster's list shows a new VM without its name for some seconds.
    ProxmoxApi::Answer list(bool named) const;

    ProxmoxApi::Answer run(const std::string& method, const std::string& path, const ProxmoxApi::Form& form);

    ProxmoxApi::Answer poll();

    ProxmoxApi::Answer change(const std::string& method, const std::string& path, Fields f);

    // What is under /snapshot and /feature; nullopt = something else was asked.
    std::optional<ProxmoxApi::Answer> snapshot(const std::string& method, const std::vector<std::string>& parts,
                                               Fields& f);

    std::string line(const std::string& start) const;

    bool changed() const
    {
        const auto matches = [](const std::string& c)
        {
            return !c.starts_with("GET ");
        };

        return std::ranges::any_of(calls, matches);
    }
};
