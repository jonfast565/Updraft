// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutQuestions.h                                                                  |
// | Description: What a person is asked about rollouts: the form of a plan, and what they would      |
// |              approve, recall or delete.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RolloutPart.h"

#include <QString>

#include <functional>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// What a person is asked about rollouts: the form of a plan, and what they would approve, recall or delete.
class RolloutQuestions : public RolloutPart
{
public:
    using RolloutPart::RolloutPart;

    // A new plan with the policy file, channel and rings of this server's newest version rollout.
    rollout::Plan fresh() const;

    void createFor(const QString& product, const QString& version); // of what was just released
    void create();
    void createFrom(const rollout::Plan& draft, std::function<void()> saved = {});
    void edit(const QString& id);
    void remove(const QString& id);
    void approve(const QString& id);
    void recall(const QString& id);

private:
    void withCurrentPolicy(std::function<void()> then); // the working copy brought up to date first
    void recallOf(const RolloutView& v);
    QString whom(const std::vector<std::string>& ids) const; // "web01, db02 and 3 more"
    QString recallSummary(const rollout::Plan& plan, const QString& older, bool done,
                          bool goesBack) const; // `done`: recalled already; `goesBack`: machines may go to `older`
};

} // namespace updraft::fleet_ui
