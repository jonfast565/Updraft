#pragma once
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet_ui/Export.h"

#include <functional>

namespace updraft::fleet_ui {

// Signs a command with the publisher's key (read from a file only for the moment of signing) and hands the envelope to
// the fleet server's relay. The server never sees the key and cannot forge a command.
class UPDRAFT_FLEET_UI_EXPORT PushController {
public:
    using Done = std::function<void(bool ok, const QString &message)>;
    static void send(fleet_client::FleetClient *client, const fleet::Command &command, const QString &keyFile, Done done);
};

} // namespace updraft::fleet_ui
