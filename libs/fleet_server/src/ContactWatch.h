// +--------------------------------------------------------------------------------------------------+
// | File:        ContactWatch.h                                                                      |
// | Description: When each machine was last heard of, and how long it may say nothing: less for one  |
// |              whose live line stands.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertStore.h"
#include "MachineStore.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

// When each machine was last heard of, and how long it may say nothing: less for one whose live line stands.
class ContactWatch
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    static constexpr int kMissedChecks = 3;
    static constexpr int kUnknownInterval =
        24 * 60; // of a machine that does not say how often it asks: at least once a day

    ContactWatch(AlertStore& store, std::function<bool(const std::string& machine)> onLine)
        : m_store(store),
          m_onLine(std::move(onLine))
    {}

    void open(TimePoint now);

    void heard(const std::string& machine, TimePoint now) { m_heard[machine] = now; }

    void forget(const std::string& machine)
    {
        m_heard.erase(machine);
        m_lines.erase(machine);
        m_live.erase(machine);
    }

    void look(const MachineStore::Contact& contact, TimePoint now); // whether its live line stands
    TimePoint lastHeard(const MachineStore::Contact& c) const;
    int silentMinutes(const MachineStore::Contact& c, int chosen) const; // so long may it say nothing
    Json reach(const std::vector<MachineStore::Contact>& contacts) const;

    TimePoint start() const { return m_start; } // from when on this server listens

private:
    AlertStore& m_store;
    std::function<bool(const std::string& machine)> m_onLine;
    TimePoint m_start{};
    std::map<std::string, TimePoint> m_heard;
    std::map<std::string, TimePoint> m_lines;
    std::set<std::string> m_live; // machines that use the live channel
};
