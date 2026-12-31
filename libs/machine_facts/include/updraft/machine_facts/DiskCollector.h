// +--------------------------------------------------------------------------------------------------+
// | File:        DiskCollector.h                                                                     |
// | Description: Reports each local volume and the health of its disks, only reading and never       |
// |              waking a sleeping one.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/XmlElement.h"
// Every local volume of the machine and the health of its disks, for report.disks. It only reads: the system's own
// calls, and tools by absolute path with fixed arguments and a time limit, as PostureCollector. Network and pseudo file
// systems are left out before anything asks them for their size: a server that is gone would hold the question up. What
// can't be found out is unknown with a reason.

#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "updraft/model/DiskReport.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT DiskCollector
{
public:
    using Cancelled = PostureCollector::Cancelled;
    using Exec = PostureCollector::Exec;
    using Disk = DiskReport::Disk;

    static DiskReport collect(const Cancelled& cancelled); // blocks: call it off the event loop
    // A disk that sleeps is not woken for this: it is what it was in `before`.
    static DiskReport keepAsleep(DiskReport now, const DiskReport& before);

    // Linux, "" or a fake tree. A place to mount and what is mounted there; the size comes from `space`.
    struct Mount
    {
        std::string device;
        std::string type;
        std::string source;
        std::string at;
    };

    static std::vector<Mount> localMounts(std::string_view mountinfo); // each file system once, by its shortest path
    using Space = std::function<bool(const std::string& at, double* totalGb, double* usedGb)>;
    static DiskReport fromRoot(const std::string& root, const Exec& exec, const Space& space);

    // What the tools say, tested everywhere.
    static std::vector<std::string> macDisks(std::string_view plist);     // diskutil list -plist physical
    static Disk macDisk(const std::string& name, std::string_view plist); // diskutil info -plist disk0
    static void smart(int exitCode, std::string_view json, Disk* disk);   // smartctl -j
    static bool isVirtual(std::string_view model); // its health would be the hypervisor's word for nothing

private:
    static const base::XmlElement* valueOf(const base::XmlElement& dict, std::string_view key);
    static std::optional<base::XmlElement> rootDict(std::string_view plist);
    static std::string textOf(const base::XmlElement& dict, std::string_view key);
    static std::string unescaped(std::string_view s);
    static std::string poolOf(const DiskCollector::Mount& m);

    static std::vector<Disk> mac(const Exec& exec);
    static void systemVolumes(DiskReport* out); // macOS, Windows, Haiku
    static std::vector<Disk> windows();         // DiskWindows.cpp
};

} // namespace updraft::agent
