#pragma once
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/SigningKey.h"

#include <functional>

namespace updraft::fleet_ui {

// Signs a command with the publisher's key (read from a file only for the moment of signing) and hands the envelope to
// the fleet server's relay. The server never sees the key and cannot forge a command.
class UPDRAFT_FLEET_UI_EXPORT PushController {
public:
    using Done = std::function<void(bool ok, const QString &message)>;
    static void send(QtFleetClient *client, const fleet::Command &command, const keys::KeyRef &which, Done done);

private:
    // command.cosign: the first signature, left on the server for the second person.
    static void sendFirst(QtFleetClient *client, const fleet::Command &command, const std::string &secretKey, Done done);
};

} // namespace updraft::fleet_ui
