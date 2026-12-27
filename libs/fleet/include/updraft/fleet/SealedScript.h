// +--------------------------------------------------------------------------------------------------+
// | File:        SealedScript.h                                                                      |
// | Description: Opens the script of a run-script command, which travels as a SealedLetter tied to   |
// |              the command and the account (sealed_script::ScriptSealer makes them).               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Script.h"
#include "updraft/model/SealedLetter.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// Opens the script of a run-script command, which travels as a SealedLetter tied to the command and the account
// (sealed_script::ScriptSealer makes them). For every machine, also the old ones.
class UPDRAFT_FLEET_EXPORT SealedScript
{
public:
    using Open = std::function<SealedLetter::Opened(std::string_view about,
                                                    std::string_view letter)>; // with a secret key somebody else holds

    static std::string about(const Command& c) { return "script\n" + c.id + "\n" + c.account; }

    // The script of a command whose signature was checked, or of one that waits for a second signature.
    static std::optional<Script> open(const Command& c, const Open& with, std::string* why);
    // For the machine that runs it: fills in the script of a run-script command. "" when it may go on, else the refusal
    // code: clear-text (whoever passed it on could have read it), sealed-key (not for this machine's key, or damaged)
    // or script (made for a newer client: a language it does not know, for one).
    static std::string openIn(Command* c, const Open& with, std::string* why);
};

} // namespace updraft::fleet
