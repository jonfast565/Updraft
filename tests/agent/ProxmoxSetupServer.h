// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxSetupServer.h                                                                |
// | Description: A Proxmox VE server: its files in a folder, and what its tools say and do.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/RootText.h"
#include "support/TempDir.h"
#include "updraft/agent_work/ProxmoxSetup.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

// A Proxmox VE server: its files in a folder, and what its tools say and do.
struct ProxmoxSetupServer
{
    static inline const std::string kConfig =
        R"({"scope":"system","source":{"kind":"https","url":"https://u.example.com"},"root_certificate":")" UPDRAFT_TEST_ROOT
        R"(","machine_id":"m",)"
        R"("platform":"linux-amd64","products":[{"name":"p","repo":"o/r"}],"mine":7})";

    test::TempDir dir;
    std::set<std::string> pools;
    std::set<std::string> users{ "root@pam" };
    std::set<std::string> roles;
    std::set<std::string> tokens;
    std::vector<std::string> changes;
    std::vector<std::string> log;
    std::string storages = "Name Type Status\nlocal-lvm lvmthin active\n";
    std::string routes = "default via 192.168.1.1 dev vmbr0 \n192.168.1.0/24 dev vmbr0 scope link \n";
    std::string address = "4: vmbr1    inet 10.20.0.1/24 scope global vmbr1\n";
    std::string version = "pve-manager/9.3.1/0123456789abcdef (running kernel: 6.17.2-1-pve)\n";
    std::string failing;                    // the change that fails
    std::map<std::string, std::string> vms; // number -> what `qm config` says
    std::string pooled;                     // the one that is in the agent's pool
    int tokensMade = 0;
    ProxmoxSetup::Options o;

    ProxmoxSetupServer();

    std::string config() const { return base::Json::parse(kConfig)->set("state_dir", dir.filePath("state")).dump(); }

    void put(const std::string& name, const std::string& text)
    {
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath(name), text));
    }

    std::string interfaces() const { return *base::Fs::readFile(o.interfaces, 1 << 20); }

    void isolated();

    static base::Process::Outcome said(std::string text, int code = 0)
    {
        base::Process::Outcome outcome;
        outcome.started = true;
        outcome.exitCode = code;

        (code ? outcome.errorOutput : outcome.output) = std::move(text);
        return outcome;
    }

    static std::string json(const std::set<std::string>& all, const char* key);

    base::Process::Outcome run(const std::string& program, const std::vector<std::string>& a);

    std::optional<std::string> setUp(const std::string& config, std::string* why);

    std::optional<std::string> adopt(const std::string& config, const std::string& numbers, std::string* why);

    bool did(const std::string& line) const { return std::ranges::find(changes, line) != changes.end(); }
};
