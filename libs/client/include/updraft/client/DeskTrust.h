#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/client/Export.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Approvers.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::client {

// Why a request may be believed.
enum class DeskTrust {
    System,       // the operating system says the agent runs as the system
    OwnAccount,   // the agent runs as this user: any program of theirs could have sent this, so they are always asked
};

// A session or macro to ask the person about. What will happen comes from the signed command, never from the words
// beside it; the agent only adds the owner's limits, and those can only narrow it.
struct UPDRAFT_CLIENT_EXPORT DeskOffer {
    fleet::Command command;
    DeskTrust trust = DeskTrust::OwnAccount;
    bool ask = true;
    bool macros = false;     // macros may be played inside a control session
    int minutes = 1, fps = 60;
    bool hold = false;             // the person's own mouse and keyboard do nothing while somebody controls the screen
    std::string machineId;
    std::string signer;      // whose signature it is, as the trust file calls them
    bool sure() const { return trust == DeskTrust::System; }   // else any program of this user could have made that file, and the name in it

    bool macro() const { return command.action == fleet::CommandAction::Macro; }
    bool control() const { return !macro() && command.desktop.scope == fleet::DesktopGrant::Scope::Control; }

    // `sent`: the agent's offer. `system`: it is served by the system. Null, with the reason, when the command's signature,
    // expiry or target is wrong. Nothing else the messenger names is opened or believed.
    static std::optional<DeskOffer> read(const base::Json &sent, bool system, base::TimePoint now, std::string *why);
};

} // namespace updraft::client
