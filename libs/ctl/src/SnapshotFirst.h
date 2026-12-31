// +--------------------------------------------------------------------------------------------------+
// | File:        SnapshotFirst.h                                                                     |
// | Description: push --snapshot-first NAME --snapshot-vm VM: the snapshot as its own signed command |
// |              to the VM's host, before the push.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>

// push --snapshot-first NAME --snapshot-vm VM: the snapshot as its own signed command to the VM's host, before the
// push.
struct SnapshotFirst
{
    std::string name;
    std::string host;
    std::vector<std::string> vms;

    static bool wanted(const updraft::base::CommandLine& p)
    {
        return p.isSet("snapshot-first") || p.isSet("snapshot-vm") || p.isSet("vm-host");
    }

    // nullopt, with the reason printed, when the options do not add up.
    static std::optional<SnapshotFirst> from(const updraft::base::CommandLine& p, updraft::fleet::CommandAction action);

    updraft::fleet::BuiltCommand build(std::int64_t last, int minutes) const
    {
        updraft::fleet::CommandTarget target;
        target.machines = { host };

        return updraft::fleet::CommandBuilder::buildVmOp(updraft::fleet::VmEntry::Op::Snapshot, vms, target,
                                                         updraft::base::Time::now(), last, minutes, name);
    }

    // The command that goes back, to copy; never run by itself, because everything since the snapshot would be lost.
    std::string revertCommand(const updraft::base::CommandLine& p) const;

private:
    static std::optional<SnapshotFirst> no(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return std::nullopt;
    }
};
