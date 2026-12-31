// +--------------------------------------------------------------------------------------------------+
// | File:        VmsRig.h                                                                            |
// | Description: A virtual machine runner with pretend hosts in place of Fusion, UTM and Proxmox.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeHost.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/agent_work/VmRunner.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

struct VmsRig
{
    static vm_hosts::VmSettings gate();

    test::TempDir dir;
    std::shared_ptr<FakeHost> fusion = std::make_shared<FakeHost>(), utm = std::make_shared<FakeHost>(),
                              proxmox = std::make_shared<FakeHost>();
    std::map<std::string, std::vector<std::string>> results;
    std::map<std::string, std::string> output;
    std::string registry;
    std::string running = "none yet";
    std::string imageBytes = "3221225472";
    std::unique_ptr<VmRunner> runner;

    explicit VmsRig(vm_hosts::VmSettings config = gate(), bool user = true, const std::string& saved = {},
                    std::shared_ptr<FakeHost> fusionHost = {});

    std::vector<std::string> run(const std::string& id, std::vector<fleet::VmEntry> entries)
    {
        REQUIRE(runner->start(id, { std::move(entries) }));
        UPDRAFT_TRY(results.contains(id), 20000);
        return results[id];
    }
};
