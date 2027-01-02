// +--------------------------------------------------------------------------------------------------+
// | File:        RestartPlan.h                                                                       |
// | Description: One restart asked for by a signed command, from then until the machine has started  |
// |              again.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/model/BootMark.h"
#include "updraft/model/RestartConfig.h"

#include <functional>
#include <optional>
#include <string>

namespace updraft::fleet
{

// One restart asked for by a signed command, from then until the machine has started again. Everything that decides
// when is the owner's (RestartConfig): the window, how long the warning stands, how long the person may put it
// off. The plan is saved, and "applied" is only ever said of a machine that was seen to have booted since.
class UPDRAFT_FLEET_EXPORT RestartPlan
{
public:
    struct Host
    {
        std::function<base::TimePoint()> now;
        std::function<BootMark()> boot;
        std::function<std::string()> restart; // "" when the machine is on its way down, else why not
        std::function<std::string()> busy;    // work that must not be cut off ("" = none)
        std::function<void(const std::string& id, std::int64_t seq, const std::string& text)> line;
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code,
                           const std::string& detail)>
            result;                                             // final
        std::function<void(const std::string& stateJson)> save; // "" = nothing planned
        std::function<void()> changed;
    };

    static constexpr std::chrono::minutes kSlept{ 2 }; // later than this past its time, the warning is given again
    static constexpr std::chrono::minutes kGoesDownWithin{ 10 };

    RestartPlan(const RestartConfig& config, bool root, Host host);

    std::string refusal() const; // "" or why not: needs-system, already-planned
    bool start(const std::string& id, const std::string& by);
    // By the person at the machine: not before `until`, but never past the owner's limit. "" or why not: none,
    // restarting, limit, earlier.
    std::string postpone(base::TimePoint until);
    bool cancel(const std::string& id); // false: not this one, or too late

    bool holds(const std::string& id) const { return m_plan && m_plan->id == id; }

    void resume(const std::string& stateJson);
    static void abandon(const std::string& stateJson, const std::function<void(const std::string& id)>& each);
    // {command, by, at, limit, phase: planned|warning|restarting, postpone}; null when nothing is planned.
    base::Json view() const;

    bool planned() const { return m_plan.has_value(); }

    bool warns() const { return m_plan && m_plan->warned && !m_plan->issued; } // the last warning stands

    bool canPostpone() const { return m_plan && !m_plan->issued && m_plan->limit > m_plan->due; }

    std::optional<base::TimePoint> next() const; // when tick() has something to do; nothing planned: none

    // Of the one that is planned.
    base::TimePoint due() const { return m_plan->due; }

    const std::string& by() const { return m_plan->by; }

    void tick(); // every few seconds while something is planned

private:
    struct Order
    {
        std::string id;
        std::string by;
        base::TimePoint limit;
        base::TimePoint due;
        bool warned = false;
        bool waiting = false;
        std::optional<base::TimePoint> issued;
        BootMark boot;
        std::int64_t seq = 0;
    };

    static std::optional<Order> parse(const std::string& stateJson);

    std::chrono::minutes warning() const { return std::chrono::minutes(m_config.warnMinutes); }

    base::TimePoint allowed(base::TimePoint t) const { return m_config.window.nextStart(t); }

    void warn(base::TimePoint now);
    void replan(base::TimePoint now);
    void go(base::TimePoint now);
    void say(const std::string& text);
    void store();
    void finish(const std::string& outcome, const std::string& code, const std::string& detail);
    static std::string clock(base::TimePoint t);

    RestartConfig m_config;
    bool m_root;
    Host m_host;
    std::optional<Order> m_plan;
};

} // namespace updraft::fleet
