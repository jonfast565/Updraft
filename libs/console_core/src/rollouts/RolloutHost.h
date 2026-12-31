// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutHost.h                                                                       |
// | Description: What the parts of RolloutPlans need of it.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/RolloutPlans.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// What the parts of RolloutPlans need of it.
class RolloutHost
{
public:
    RolloutHost() = default;
    virtual ~RolloutHost() = default;
    RolloutHost(const RolloutHost&) = delete;
    RolloutHost& operator=(const RolloutHost&) = delete;

    virtual QPointer<QObject> guard() = 0; // null once it is gone: for answers that come later
    virtual QtFleetClient* client() const = 0;
    virtual publish::PlanStore& store() = 0;
    virtual Publishing* publishing() const = 0; // null: a person copies what was approved
    virtual const Trust& trust() const = 0;
    virtual PrivateScripts* scripts() const = 0; // null: it can't encrypt any
    virtual const RolloutPlans::Ask& ask() const = 0;
    virtual const RolloutPlans::Names& names() const = 0;

    virtual const RolloutView* view(const QString& id) const = 0;
    virtual rollout::Inventory inventory() const = 0;

    virtual bool busy(const QString& id) const = 0; // something about it is on the way
    virtual void begin(const QString& id) = 0;
    virtual void release(const QString& id) = 0;
    virtual void finish(const QString& id, const QString& text, ui_style::Tone tone) = 0; // released, and told

    virtual void announce(const rollout::Plan& p, const rollout::Verdict& v) = 0;
    virtual void notice(const QString& text, ui_style::Tone tone) = 0;
    virtual void refresh() = 0;

    // What a person decided.
    virtual bool save(const rollout::Plan& plan) = 0;
    virtual void remove(const QString& id) = 0;
    virtual void approveRing(const QString& id, const RolloutPlans::Decision& d) = 0;
    virtual void recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back) = 0;
};

} // namespace updraft::fleet_ui
