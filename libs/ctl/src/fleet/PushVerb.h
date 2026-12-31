// +--------------------------------------------------------------------------------------------------+
// | File:        PushVerb.h                                                                          |
// | Description: updraftctl fleet push: finds the machines and the key, has the action's class make  |
// |              the command, approves and sends it.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"
#include "push/PushAction.h"
#include "SnapshotFirst.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Trust.h"

#include <memory>
#include <optional>
#include <string>

class SealedCommand;

// updraftctl fleet push: finds the machines and the key, has the action's class make the command, approves and sends
// it.
class PushVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

private:
    // For whom a push is, who approves it, and how it goes out.
    struct Way
    {
        updraft::fleet::CommandAction action;
        updraft::fleet::CommandTarget target;
        std::optional<SnapshotFirst> first;
        updraft::keys::ApprovalKey key;
        std::optional<updraft::Trust> trust;
        std::string account;
        bool needsTwo = false;
        int minutes = 0;                       // how long it stays valid
        std::shared_ptr<SealedCommand> sealed; // a script
    };

    // Who the push is for. A condition or a tag is judged now and becomes the machines it holds for: only names are
    // signed.
    int readTarget(updraft::fleet::CommandTarget* target) const;
    // Finds the key and whose it is. Anything but kOk ends the push.
    int readApproval(const PushAction& content, Way* way) const;
    static std::string problem(const PushAction& content, const Way& way);
    int minutesOf(const PushAction& content, const Way& way) const;
    updraft::fleet::BuiltCommand build(const PushAction& content, const Way& way, std::int64_t last) const;
    int buildAndSend(const PushAction& content, Way* way) const;
    int send(const PushAction& content, const Way& way, const updraft::fleet::Command& command) const;
    void sayNext(const PushAction& content, const Way& way, const std::string& id, std::ostream& say) const;
    int pushFirst(const updraft::fleet::BuiltCommand& built, const std::string& secretKey) const;
};
