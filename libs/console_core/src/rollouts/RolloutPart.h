// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutPart.h                                                                       |
// | Description: What the parts of RolloutPlans share: who approves a plan, and how they tell the    |
// |              person.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RolloutHost.h"

#include <QString>

#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// What the parts of RolloutPlans share: who approves a plan, and how they tell the person.
class RolloutPart
{
public:
    explicit RolloutPart(RolloutHost& host)
        : m_host(host)
    {}

    RolloutPart(const RolloutPart&) = delete;
    RolloutPart& operator=(const RolloutPart&) = delete;

protected:
    ~RolloutPart() = default;

    static QString q(const std::string& s) { return QString::fromStdString(s); }

    bool publishes(const rollout::Plan& p) const;
    bool byServer(const rollout::Plan& p) const; // no key here: the fleet server approves

    const RolloutView* view(const QString& id) const { return m_host.view(id); }

    void finish(const QString& id, const QString& text, ui_style::Tone tone) { m_host.finish(id, text, tone); }

    void notice(const QString& text, ui_style::Tone tone) { m_host.notice(text, tone); }

    // The versions machines would go back to when the plan's version is recalled.
    static std::vector<std::string> wayBack(const publish::PolicyFile& policy, const rollout::Plan& p);

    RolloutHost& m_host;
};

} // namespace updraft::fleet_ui
