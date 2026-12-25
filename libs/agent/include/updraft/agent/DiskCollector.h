#pragma once
// Every local volume of the machine and the health of its disks, for report.disks. It only reads: the system's own calls, and tools by
// absolute path with fixed arguments and a time limit, as PostureCollector. Network and pseudo file systems are left out before anything
// asks them for their size: a server that is gone would hold the question up. What can't be found out is unknown with a reason.

#include "updraft/agent/Export.h"
#include "updraft/agent/PostureCollector.h"
#include "updraft/model/DiskReport.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

class UPDRAFT_AGENT_EXPORT DiskCollector {
public:
    using Cancelled = PostureCollector::Cancelled;
    using Exec = PostureCollector::Exec;
    using Disk = DiskReport::Disk;

    static DiskReport collect(const Cancelled &cancelled);   // blocks: call it off the event loop
    // A disk that sleeps is not woken for this: it is what it was in `before`.
    static DiskReport keepAsleep(DiskReport now, const DiskReport &before);

    // Linux, "" or a fake tree. A place to mount and what is mounted there; the size comes from `space`.
    struct Mount { std::string device, type, source, at; };
    static std::vector<Mount> localMounts(std::string_view mountinfo);   // each file system once, by its shortest path
    using Space = std::function<bool(const std::string &at, double *totalGb, double *usedGb)>;
    static DiskReport fromRoot(const std::string &root, const Exec &exec, const Space &space);

    // What the tools say, tested everywhere.
    static std::vector<std::string> macDisks(std::string_view plist);     // diskutil list -plist physical
    static Disk macDisk(const std::string &name, std::string_view plist);   // diskutil info -plist disk0
    static void smart(int exitCode, std::string_view json, Disk *disk);     // smartctl -j
    static bool isVirtual(std::string_view model);                         // its health would be the hypervisor's word for nothing

private:
    static std::vector<Disk> mac(const Exec &exec);
    static void systemVolumes(DiskReport *out);              // macOS, Windows, Haiku
    static std::vector<Disk> windows();                      // DiskWindows.cpp
};

} // namespace updraft::agent
