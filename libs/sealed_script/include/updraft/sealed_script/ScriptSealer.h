#pragma once
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/sealed/SealedBox.h"
#include "updraft/sealed_script/KnownMachines.h"
#include "updraft/sealed_script/MachineCard.h"

#include <vector>

namespace updraft::sealed_script {

// The machines a target means right now, and what is known about their keys. Groups and "everyone" become a list: a machine
// that joins later has no key in the command.
class UPDRAFT_SEALED_SCRIPT_EXPORT Recipients {
public:
    struct Machine {
        std::string id, name;
        MachineCard card;
    };
    std::vector<Machine> ready;          // can be sent it (new ones included)
    std::vector<std::string> first;      // names: keys this computer sees for the first time
    std::vector<std::string> without;    // names: no key, so they can't read it
    std::vector<Machine> changed;        // another key than before

    bool lost = false;                   // a machine whose key was known has none now, or another

    // `machines`: the "machines" of GET /admin/machines.
    static Recipients of(const base::Json &machines, const fleet::CommandTarget &target, const KnownMachines &known);
    int count() const { return int(ready.size() + without.size() + changed.size()); }
    std::string problem() const;         // why nothing may be sealed; "" = it may
    std::map<std::string, std::string> identities() const;   // for KnownMachines::remember, once it is sent

private:
    static std::string someOf(const std::vector<std::string> &names);
};

// Makes and opens fleet::SealedScript.
class UPDRAFT_SEALED_SCRIPT_EXPORT ScriptSealer {
public:
    // The run-script command `c` with its script sealed to `to` and the signer. c.script stays, for the caller's own use; it is
    // not in the encoded command.
    static fleet::BuiltCommand seal(fleet::Command c, const Recipients &to, std::string_view signingKey);
    // On the machine: the script of a command whose signature was checked.
    static std::optional<fleet::Script> open(const fleet::Command &c, const std::string &machine, const sealed::SealedBox::Keys &mine, std::string *why);
    // For the signer: the same from the parts the server kept.
    static std::optional<fleet::Script> openOwn(const std::string &command, const fleet::SealedScript &s, const sealed::SealedBox::Keys &mine);

private:
    static std::string about(const std::string &command, const std::string &sealTo);
    static std::optional<fleet::Script> unlock(const std::string &command, const fleet::SealedScript &s, const std::string &slot,
                                               const sealed::SealedBox::Keys &mine, std::string *why);
};

} // namespace updraft::sealed_script
