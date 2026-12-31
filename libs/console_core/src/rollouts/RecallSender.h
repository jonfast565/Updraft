// +--------------------------------------------------------------------------------------------------+
// | File:        RecallSender.h                                                                      |
// | Description: Recalls the version of a rollout for a person, and lets machines go back to what    |
// |              the person was shown.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PolicyRelease.h"
#include "RolloutPart.h"

#include <QString>

#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// Recalls the version of a rollout for a person, and lets machines go back to what the person was shown.
class RecallSender : public RolloutPart
{
public:
    RecallSender(RolloutHost& host, PolicyRelease& release)
        : RolloutPart(host),
          m_release(release)
    {}

    void recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back);

private:
    void byTheServer(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back);
    void here(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back);

    PolicyRelease& m_release;
};

} // namespace updraft::fleet_ui
