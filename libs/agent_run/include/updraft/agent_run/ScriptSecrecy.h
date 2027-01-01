// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptSecrecy.h                                                                     |
// | Description: The machine's side of encrypted scripts and file operations: opens what a verified  |
// |              command has with this machine's own key, and seals its output for whoever signed    |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_run/Export.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/model/SealedFiles.h"
#include "updraft/model/SealedOutput.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::agent
{

// The machine's side of encrypted scripts and file operations: opens what a verified command has with this machine's
// own key, and seals its output for whoever signed it. Engine thread only.
class UPDRAFT_AGENT_RUN_EXPORT ScriptSecrecy
{
public:
    ScriptSecrecy(const MachineIdentity& identity, std::string machine)
        : m_identity(identity),
          m_machine(std::move(machine))
    {}

    // SealedScript::openIn, or SealedFileJob::openIn, with this machine's key.
    std::string open(fleet::Command* c, std::string* why) const;

    // The output of the one script that runs, for those who signed it.
    void begin(const fleet::Command& c, const fleet::ApprovedBy& by);

    void end() { m_command.clear(); }

    bool seals(const std::string& command) const { return !command.empty() && command == m_command; }

    std::string seal(std::int64_t seq, const std::string& stream, const std::string& data); // base64; "" on error

    std::int64_t lastSeq() const { return m_seq; }

private:
    const MachineIdentity& m_identity;
    std::string m_machine;
    std::string m_command;
    std::vector<std::string> m_readers;
    std::int64_t m_seq = 0;
};

} // namespace updraft::agent
