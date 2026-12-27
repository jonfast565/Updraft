#include "updraft/model/DiskReport.h"

#include "updraft/base/Text.h"
#include "updraft/model/ComputerDetails.h"

#include <algorithm>
#include <cmath>

namespace updraft
{

using base::Json;
using Health = DiskReport::Health;

namespace
{

constexpr double kMostGb = 1024.0 * 1024 * 1024; // an exbibyte

double hundredth(double gb)
{
    return std::floor(gb * 100 + 0.5) / 100;
} // old computers have disks of 0.1 GB, and a 68K Mac no std::round

bool validSize(const Json& v)
{
    return v.isNumber() && std::isfinite(v.asNumber()) && v.asNumber() >= 0 && v.asNumber() <= kMostGb;
}

// One plain line of at most `most` characters.
bool validText(const Json& v, std::size_t most)
{
    return v.isString() && base::Text::utf16Length(v.asString()) <= most &&
           ComputerDetails::tidy(v.asString()) == v.asString();
}

bool validName(std::string_view name)
{
    return !name.empty() && name.size() <= DiskReport::kMaxName && name.front() != '-' && name.back() != '-' &&
           std::all_of(name.begin(), name.end(),
                       [](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
                       });
}

std::optional<Health> healthFrom(const std::string& name)
{
    for (const Health h : { Health::Good, Health::Failing, Health::Unknown })
    {
        if (DiskReport::healthName(h) == name)
        {
            return h;
        }
    }

    return std::nullopt;
}

bool readVolume(const Json& j, DiskReport::Volume* v)
{
    if (!j["name"].isString() || !validName(j["name"].asString()) || !validText(j["shown"], DiskReport::kMaxText) ||
        !validSize(j["total_gb"]) || !validSize(j["used_gb"]))
    {
        return false;
    }

    *v = { j["name"].asString(), j["shown"].asString(), j["total_gb"].asNumber(), j["used_gb"].asNumber() };
    return v->totalGb > 0 && v->usedGb <= v->totalGb;
}

bool readDisk(const Json& j, DiskReport::Disk* d)
{
    const auto health = healthFrom(j["health"].asString());

    if (!health || !validText(j["name"], DiskReport::kMaxName) || j["name"].asString().empty() ||
        !validSize(j["size_gb"]))
    {
        return false;
    }

    if (!j["model"].isNull() && !validText(j["model"], DiskReport::kMaxText))
    {
        return false;
    }

    if (!j["reason"].isNull() && (!j["reason"].isString() || !validName(j["reason"].asString())))
    {
        return false;
    }

    *d = { j["name"].asString(), j["model"].asString(), j["size_gb"].asNumber(), *health, j["reason"].asString() };
    return true;
}

} // namespace

int DiskReport::Volume::usedPercent() const
{
    return totalGb > 0 ? int(std::floor(std::clamp(usedGb / totalGb, 0.0, 1.0) * 100)) : 0;
}

std::string DiskReport::healthName(Health h)
{
    return h == Health::Good ? "good" : h == Health::Failing ? "failing" : "unknown";
}

std::string DiskReport::nameFor(std::string_view shown)
{
    constexpr std::string_view kMacVolumes = "/Volumes/";
    if (shown.substr(0, kMacVolumes.size()) == kMacVolumes)
    {
        shown.remove_prefix(kMacVolumes.size());
    }

    std::string out;

    for (const char c : shown)
    {
        const char low = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        const bool keep = (low >= 'a' && low <= 'z') || (low >= '0' && low <= '9');
        if (keep)
        {
            out += low;
        }
        else if (!out.empty() && out.back() != '-')
        {
            out += '-';
        }
    }

    out.resize(std::min(out.size(), kMaxName - 4)); // room for "-2"

    while (!out.empty() && out.back() == '-')
    {
        out.pop_back();
    }

    return out.empty() ? "volume" : out;
}

void DiskReport::add(std::string shown, bool system, double totalGb, double usedGb)
{
    const double total = hundredth(totalGb);

    if (volumes.size() >= kMost || !(total > 0) || total > kMostGb)
    {
        return;
    }

    const auto taken = [this](const std::string& n)
    {
        return std::any_of(volumes.begin(), volumes.end(),
                           [&n](const Volume& v)
                           {
                               return v.name == n;
                           });
    };

    const std::string base = system ? std::string(kSystem) : nameFor(shown);
    std::string name = base;

    // only the system's own volume is called that
    for (int n = 2; taken(name) || (!system && name == kSystem); ++n)
    {
        name = base + "-" + std::to_string(n);
    }

    volumes.push_back(
        { std::move(name), ComputerDetails::tidy(shown), total, std::clamp(hundredth(usedGb), 0.0, total) });
}

Json DiskReport::toJson() const
{
    Json vs = Json::Array{}, ds = Json::Array{};

    for (const Volume& v : volumes)
    {
        vs.push(Json().set("name", v.name).set("shown", v.shown).set("total_gb", v.totalGb).set("used_gb", v.usedGb));
    }

    for (const Disk& d : disks)
    {
        Json o = Json()
                     .set("name", base::Text::leftUtf16(ComputerDetails::tidy(d.name), kMaxName))
                     .set("size_gb", hundredth(d.sizeGb))
                     .set("health", healthName(d.health));

        if (const std::string model = ComputerDetails::tidy(d.model); !model.empty())
        {
            o.set("model", model);
        }

        if (d.health == Health::Unknown)
        {
            o.set("reason", d.reason.empty() ? std::string("failed") : d.reason);
        }

        if (ds.size() < kMost)
        {
            ds.push(std::move(o));
        }
    }

    return Json().set("volumes", std::move(vs)).set("disks", std::move(ds));
}

std::optional<DiskReport> DiskReport::read(const Json& j)
{
    if (!j.isObject() || !j["volumes"].isArray() || !j["disks"].isArray() || j["volumes"].size() > kMost ||
        j["disks"].size() > kMost)
    {
        return std::nullopt;
    }

    DiskReport r;

    for (const Json& one : j["volumes"].array())
    {
        Volume v;

        if (!readVolume(one, &v) || std::any_of(r.volumes.begin(), r.volumes.end(),
                                                [&v](const Volume& o)
                                                {
                                                    return o.name == v.name;
                                                }))
        {
            return std::nullopt;
        }

        r.volumes.push_back(std::move(v));
    }

    for (const Json& one : j["disks"].array())
    {
        Disk d;

        if (!readDisk(one, &d))
        {
            return std::nullopt;
        }

        r.disks.push_back(std::move(d));
    }

    return r;
}

std::map<std::string, Json> DiskReport::facts() const
{
    std::map<std::string, Json> out;
    int fullest = -1;

    for (const Volume& v : volumes)
    {
        const std::string at = "volume." + v.name;
        out[at + ".free_gb"] = hundredth(v.totalGb - v.usedGb);
        out[at + ".total_gb"] = v.totalGb;
        out[at + ".used_percent"] = v.usedPercent();
        fullest = std::max(fullest, v.usedPercent());
    }

    if (fullest >= 0)
    {
        out["disks.fullest_percent"] = fullest;
    }

    const auto any = [this](Health h)
    {
        return std::any_of(disks.begin(), disks.end(),
                           [h](const Disk& d)
                           {
                               return d.health == h;
                           });
    };

    out["disks.failing"] = any(Health::Failing) ? "yes" : disks.empty() || any(Health::Unknown) ? "unknown" : "no";
    return out;
}

} // namespace updraft
