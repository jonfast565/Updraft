// +--------------------------------------------------------------------------------------------------+
// | File:        PushController.h                                                                    |
// | Description: Approves a command with this person's own key and hands the envelope to the fleet   |
// |              server.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/KeyRef.h"

#include <functional>
#include <optional>

namespace updraft::fleet_ui
{

// Approves a command with this person's own key and hands the envelope to the fleet server. The server never sees the
// key.
class UPDRAFT_CONSOLE_CORE_EXPORT PushController
{
public:
    using Done = std::function<void(bool ok, const QString& message)>;
    // The command as this key's account sends it: under its name, and numbered after its own last one. Nothing with
    // *why when machines would refuse it.
    static std::optional<fleet::Command> stamp(QtFleetClient* client, fleet::Command c, const std::string& publicKey,
                                               std::string* why);
    static void send(QtFleetClient* client, const fleet::Command& command, const keys::KeyRef& which, Done done);

private:
    // command.needsTwo: the first signature, left on the server for the second person.
    static void sendFirst(QtFleetClient* client, const fleet::Command& command, const std::string& secretKey,
                          Done done);
};

} // namespace updraft::fleet_ui
