// +--------------------------------------------------------------------------------------------------+
// | File:        SealedCommand.h                                                                     |
// | Description: Scripts, which the fleet server can't read: who can be sent one, and their output   |
// |              opened again.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/model/Trust.h"
#include "updraft/sealed_script/PageReader.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// Scripts, which the fleet server can't read: who can be sent one, and their output opened again.
class SealedCommand
{
public:
    struct Server
    {
        std::string url;
        std::string tokenFile;
    };

    // Which machines there are and whose keys somebody vouched for. nullptr and *why when that can't be found out.
    static std::shared_ptr<SealedCommand> prepare(const updraft::base::CommandLine& p, const Server& server,
                                                  std::string* why);
    // Its script sealed to the machines it names, `secretKey`, and with c.needsTwo whoever may sign it as the second
    // person. Machines that can't be sent one are an error, or left out and said on stderr.
    updraft::fleet::BuiltCommand seal(updraft::fleet::BuiltCommand built, const std::string& secretKey,
                                      const updraft::Trust& trust, bool leaveOut) const;

    // A target of groups, or everyone, is whoever the server lists now: they are shown, and false when the person did
    // not say yes.
    bool agreed(const updraft::fleet::CommandTarget& target, bool leaveOut) const;

    // Opens answers with --key (or UPDRAFT_APPROVAL_KEY) when there is one. nullptr and *why for a key that can't be
    // read.
    static std::shared_ptr<updraft::sealed_script::PageReader> reader(const updraft::base::CommandLine& p,
                                                                      const Server& server, std::string* why);

    static std::shared_ptr<updraft::sealed_script::PageReader> reader(const updraft::base::CommandLine& p,
                                                                      std::string* why)
    {
        return reader(p, { p.value("server"), p.value("token-file") }, why);
    }

    // The keys of a machine as far as somebody vouched for them; empty: nobody did, or this computer doesn't know the
    // fleet's root.
    static std::vector<std::string> machineKeys(const updraft::base::CommandLine& p, const Server& server,
                                                const std::string& machine);

    using Enrolled = std::vector<updraft::certs::EnrolledMachine>;
    static std::optional<Enrolled> enrolled(const updraft::base::CommandLine& p, const Server& server,
                                            std::string* why);

private:
    updraft::base::Json m_machines;
    Enrolled m_enrolled;
};
