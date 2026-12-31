// +--------------------------------------------------------------------------------------------------+
// | File:        SentCommand.h                                                                       |
// | Description: A command sent earlier, as the server gives it back.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Script.h"
#include "updraft/model/Account.h"
#include "updraft/model/Trust.h"

namespace updraft::fleet
{

// A command sent earlier, as the server gives it back. It is read only when an account in the trust file signed those
// very bytes and it is the one asked for; whether it has expired does not matter.
class UPDRAFT_FLEET_EXPORT SentCommand
{
public:
    static std::optional<Command> read(std::string_view envelope, std::string_view id, const Trust& trust,
                                       base::TimePoint now, std::string* why);
    // What was signed under this id, for whoever has to know what may be believed of its output. Only the signature
    // says so, never the server. It counts as of the day it was made, so also after that certificate has ended; not
    // when the account or the certificate is gone from the trust file.
    enum class Kind
    {
        Unknown, // nothing shows it; also what a key of the server signed, a script of automation aside
        Script,  // a person's: only the machine's own signature makes its output true
        // automation signed it and nobody else: the fleet server has that key and can open what it wrote
        AutomaticScript,
        Other, // of a person, and no script: its output is clear text
    };
    static Kind kind(std::string_view envelope, std::string_view id, const Trust& trust);

private:
    static std::optional<Command> approvedCommand(const Account& a, const CommandEnvelope& e, const Signature& s,
                                                  const Trust& trust);
};

} // namespace updraft::fleet
