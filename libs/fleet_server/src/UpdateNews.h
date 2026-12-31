// +--------------------------------------------------------------------------------------------------+
// | File:        UpdateNews.h                                                                        |
// | Description: What is new in the update folder, and for which machines: for the hint an agent     |
// |              gets over its line (LiveChannel.h), so that it need not wait for its next check.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MachineStore.h"
#include "UpdateFolder.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// What is new in the update folder, and for which machines: for the hint an agent gets over its line (LiveChannel.h),
// so that it need not wait for its next check. An agent says which policy and catalogue it has; it hears of another one
// only when something in there that concerns its products differs. When that isn't known (an edition from before this
// start, a machine that names no products), it is told.
//
// Nothing here is checked: a hint only makes the agent look, and what it finds it checks as ever. Used under the
// server's lock.
class UpdateNews
{
public:
    using Json = updraft::base::Json;

    UpdateNews(const UpdateFolder& updates, const MachineStore& machines)
        : m_updates(updates),
          m_machines(machines)
    {}

    bool look(); // reads the folder again; whether there is anything new in it
    // A mark for what this machine should fetch; "" = nothing. `seen` is its "updates_seen": {"policy": serial,
    // "catalog": serial}.
    std::string waitsFor(const std::string& machine, const Json& seen) const;

    std::string trustFor(std::string_view seen) const
    {
        return m_trust == seen ? std::string() : m_trust;
    } // the same for its trust file

private:
    struct Edition
    {
        std::int64_t serial = -1;
        std::string rest;                         // digest of what concerns every machine
        std::map<std::string, std::string> parts; // product -> digest
        static Edition policy(const Json& file);
        static Edition catalog(const Json& file);
        bool concerns(const Edition& before, const std::vector<std::string>& products) const;
        void addParts(const Json& byName); // {"<product>": {...}}
    };

    struct File
    {
        std::string text;             // digest
        std::deque<Edition> editions; // the newest last
        bool take(const std::string& bytes, Edition (*read)(const Json&));
        bool waits(const Json& seen, const std::vector<std::string>& products) const;

        std::string mark() const { return editions.empty() ? std::string() : std::to_string(editions.back().serial); }
    };

    static constexpr std::size_t kEditions = 32;

    static std::string digest(const updraft::base::Json& j);

    const UpdateFolder& m_updates;
    const MachineStore& m_machines;
    File m_policy;
    File m_catalog;
    std::string m_trust; // Trust::seenAs(); "" = none
};
