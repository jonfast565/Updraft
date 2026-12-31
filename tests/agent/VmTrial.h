// +--------------------------------------------------------------------------------------------------+
// | File:        VmTrial.h                                                                           |
// | Description: The runner with a real hypervisor, in a folder of its own.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/fleet/VmEntry.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmPower.h"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

// The runner with a real hypervisor, in a folder of its own. Whatever it made and didn't delete goes with it.
class VmTrial
{
public:
    explicit VmTrial(const std::string& hypervisor);
    ~VmTrial();
    VmTrial(const VmTrial&) = delete;
    VmTrial& operator=(const VmTrial&) = delete;

    std::string name(const std::string& end) const { return m_prefix + end; }

    updraft::fleet::VmEntry entry(updraft::fleet::VmEntry::Op op, const std::string& name) const;
    updraft::fleet::VmEntry create(const std::string& name, int number) const; // number: the last of its MAC
    updraft::fleet::VmEntry copy(const std::string& name, const std::string& of, int number) const;

    std::string refusal(const updraft::fleet::VmEntry& entry) const;
    std::vector<std::string> run(std::vector<updraft::fleet::VmEntry> entries); // outcome, code, detail
    void does(std::vector<updraft::fleet::VmEntry> entries);                    // and it has to succeed
    void restart(); // the agent: a new runner with what the last one saved

    updraft::vm_hosts::VmPower power(const std::string& name) const;
    std::string pictureType(const std::string& name) const;

    std::size_t owned() const { return m_runner->owned().size(); }

    std::string left() const; // files of VMs that are gone

    bool suspends() const { return m_hypervisor != "qemu"; }

    bool snapshots() const { return m_hypervisor == "fusion"; }

private:
    updraft::test::TempDir m_dir;
    std::string m_hypervisor;
    std::string m_prefix;
    updraft::vm_hosts::VmSettings m_settings;
    std::shared_ptr<updraft::vm_hosts::VmHost> m_host;
    std::map<std::string, std::vector<std::string>> m_results;
    std::string m_output;
    std::string m_registry;
    std::unique_ptr<updraft::agent::VmRunner> m_runner;
    int m_commands = 0;
};
