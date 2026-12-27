// +--------------------------------------------------------------------------------------------------+
// | File:        DiskReport.h                                                                        |
// | Description: The volumes of one machine and the health of its disks.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// The volumes of one machine and the health of its disks. Sent with `report.disks`, because names of volumes are the
// owner's own words. Agents, old clients and the fleet server share it: who writes it, who checks it and what rules can
// ask is one definition.
struct UPDRAFT_MODEL_EXPORT DiskReport
{
    static constexpr std::size_t kMost = 32; // of each list
    static constexpr std::size_t kMaxName = 40;
    static constexpr std::size_t kMaxText = 100;
    static constexpr const char* kSystem = "system"; // the volume the system starts from, on every system

    struct UPDRAFT_MODEL_EXPORT Volume
    {
        std::string name;  // for rules: "system", "home", "d"
        std::string shown; // as the machine calls it: "/home", "D:"
        double totalGb = 0;
        double usedGb = 0;
        int usedPercent() const; // rounded down: 100 only when nothing is left
        bool operator==(const Volume&) const = default;
    };
    enum class Health
    {
        Good,
        Failing,
        Unknown
    };

    struct Disk
    {
        std::string name; // "disk0", "sda"
        std::string model;
        double sizeGb = 0;
        Health health = Health::Unknown;
        std::string reason; // why it is unknown: virtual, no-tool, permission, unsupported, failed, timeout
        bool operator==(const Disk&) const = default;
    };

    std::vector<Volume> volumes;
    std::vector<Disk> disks;

    // Gives the volume a name of its own made from `shown`, and drops it when there are kMost or its size is not known.
    void add(std::string shown, bool system, double totalGb, double usedGb);
    static std::string nameFor(std::string_view shown); // "/var/log" -> "var-log", "D:\\" -> "d"
    static std::string healthName(Health h);            // "good", "failing", "unknown"

    base::Json toJson() const;                                  // {"volumes":[...],"disks":[...]}
    static std::optional<DiskReport> read(const base::Json& j); // null when any of it is not as it should be
    // What rules ask for: volume.<name>.*, disks.fullest_percent and disks.failing. "unknown" unless every disk was
    // judged.
    std::map<std::string, base::Json> facts() const;
    bool operator==(const DiskReport&) const = default;

    static double hundredth(double gb);
    static bool validSize(const base::Json& v);
    static bool validText(const base::Json& v, std::size_t most);
    static bool validName(std::string_view name);
    static std::optional<DiskReport::Health> healthFrom(const std::string& name);
    static bool readVolume(const base::Json& j, DiskReport::Volume* v);
    static bool readDisk(const base::Json& j, DiskReport::Disk* d);
};

} // namespace updraft
