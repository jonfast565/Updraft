// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyRelease.h                                                                     |
// | Description: Brings an approved policy to where machines look for it, or has the fleet server    |
// |              approve and publish it.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RolloutPart.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyFile.h"

#include <QString>

#include <functional>
#include <string>

namespace updraft::fleet_ui
{

// Brings an approved policy to where machines look for it, or has the fleet server approve and publish it.
class PolicyRelease : public RolloutPart
{
public:
    using RolloutPart::RolloutPart;

    // Has the fleet server make these changes to the policy at `file`, which was `before`. `then` gets the new one; it
    // is written there.
    using Changed = std::function<void(const publish::PolicyFile& policy, const QString& warnings)>;
    void askServer(const QString& id, const std::string& file, const publish::PolicyFile& before,
                   const publish::PolicyChanges& changes, Changed then);
    // Puts the plan's approved policy where machines look; `signedText` is what was done before that.
    void publish(const QString& id, const publish::PolicyFile& policy, const QString& signedText);
    void publishAgain(const QString& id);

private:
    QString overtaken(const QString& id, const publish::PolicyFile& ours,
                      const publish::PolicyFile& theirs); // what to tell the person
};

} // namespace updraft::fleet_ui
