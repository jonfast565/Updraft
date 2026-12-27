// +--------------------------------------------------------------------------------------------------+
// | File:        InstallLogEntry.h                                                                   |
// | Description: What an install run installed, shared by the installer runtime, swap, setup and the |
// |              agent.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>
#include <vector>

namespace updraft
{

// What an install run installed, shared by the installer runtime, swap, setup and the agent.
struct InstallLogEntry
{
    std::string kind; // file | dir | symlink | envpath | envvar | ...
    std::string target;
    std::string meta;
    std::string section; // id of the script section that installed it ("" = outside any section); Modify removes by it

    bool operator==(const InstallLogEntry&) const = default;

    // The install record's JSON for one entry ("section" only when set, so older readers and records stay as they
    // were).
    base::Json toJson() const
    {
        base::Json json = base::Json().set("kind", kind).set("target", target).set("meta", meta);

        if (!section.empty())
        {
            json.set("section", section);
        }

        return json;
    }

    // Fields that are missing or not strings read as "".
    static InstallLogEntry fromJson(const base::Json& o)
    {
        return { o["kind"].asString(), o["target"].asString(), o["meta"].asString(), o["section"].asString() };
    }

    static base::Json toJson(const std::vector<InstallLogEntry>& log)
    {
        base::Json::Array object;

        for (const InstallLogEntry& e : log)
        {
            object.push_back(e.toJson());
        }

        return base::Json(std::move(object));
    }

    // An entry that is not an object reads as an empty one, as it always has (uninstall skips its unknown kind).
    static std::vector<InstallLogEntry> fromJsonArray(const base::Json& a)
    {
        std::vector<InstallLogEntry> out;

        for (const base::Json& v : a.array())
        {
            out.push_back(fromJson(v));
        }

        return out;
    }
};

using InstallLog = std::vector<InstallLogEntry>;

} // namespace updraft
