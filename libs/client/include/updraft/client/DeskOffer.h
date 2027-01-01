// +--------------------------------------------------------------------------------------------------+
// | File:        DeskOffer.h                                                                         |
// | Description: A session or macro to ask the person about.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/client/DeskTrust.h"
#include "updraft/client/Export.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"

#include <optional>
#include <string>

namespace updraft::client
{

// A session or macro to ask the person about. What will happen comes from the signed command, never from the words
// beside it; the agent only adds the owner's limits, and those can only narrow it.
struct UPDRAFT_CLIENT_EXPORT DeskOffer
{
    fleet::Command command;
    DeskTrust trust = DeskTrust::OwnAccount;
    bool ask = true;
    bool macros = false;                      // macros may be played inside a session while it has control
    std::string whyNotControl;                // why control can't be taken, as the viewer is told; "" = it can
    std::string whyNotSound = "sound-off";    // likewise: what the machine plays, and the viewer's voice
    std::string whyNotMicrophone = "mic-off"; // likewise; "" = the person is asked each time
    int minutes = 1;
    int fps = 60;
    bool hold = false; // the person's own mouse and keyboard do nothing while somebody controls the screen
    std::string machineId;
    std::string signer; // whose signature it is, as the trust file calls them

    bool sure() const
    {
        return trust == DeskTrust::System;
    } // else any program of this user could have made that file, and the name in it

    bool macro() const { return command.action == fleet::CommandAction::Macro; }

    bool sound() const { return !macro() && whyNotSound.empty(); }

    // The person allowed only the screen.
    void narrow() { whyNotControl = whyNotSound = whyNotMicrophone = "only-see"; }

    bool control() const
    {
        return !macro() && command.desktop.scope == fleet::DesktopGrant::Scope::Control && whyNotControl.empty();
    }

    // `sent`: the agent's offer. `system`: it is served by the system. Null, with the reason, when the command's
    // signature, expiry or target is wrong. Nothing else the messenger names is opened or believed.
    static std::optional<DeskOffer> read(const base::Json& sent, bool system, base::TimePoint now, std::string* why);
};

} // namespace updraft::client
