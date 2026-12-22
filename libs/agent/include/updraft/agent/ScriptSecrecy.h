#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/sealed/SealedBox.h"

#include <cstdint>
#include <optional>
#include <string>

namespace updraft::agent {

// The machine's side of encrypted scripts (scripts.encryption): opens the script of a verified command, seals its output
// for whoever signed it, and says which key to seal to. Engine thread only.
class UPDRAFT_AGENT_EXPORT ScriptSecrecy {
public:
    using Encryption = AgentConfig::Scripts::Encryption;
    ScriptSecrecy(Encryption mode, std::string machine) : m_mode(mode), m_machine(std::move(machine)) {}

    // Reads (or makes) the machine's lasting key. False and *why when it can't: sealed scripts are refused then.
    bool load(const std::string &keyFile, std::string *why);
    // The machine's public keys as a report record; null when it takes no sealed scripts.
    base::Json record() const;

    // Fills in the script of a run-script command. "" when it may go on, else the refusal code:
    // sealed-off, sealed-key (not for this machine, or damaged) or clear-text (only encrypted ones are taken).
    std::string open(fleet::Command *c, std::string *why) const;

    // The output of the one script that runs.
    void begin(const fleet::Command &c);
    void end() { m_command.clear(); }
    bool seals(const std::string &command) const { return !command.empty() && command == m_command; }
    std::string seal(std::int64_t seq, const std::string &stream, const std::string &data);   // base64; "" on error
    std::int64_t lastSeq() const { return m_seq; }

private:
    Encryption m_mode;
    std::string m_machine;
    fleet::MachineKey m_key;
    std::optional<sealed::SealedBox::Keys> m_box;
    std::string m_command, m_sealTo;
    std::int64_t m_seq = 0;
};

} // namespace updraft::agent
