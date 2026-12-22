#include "updraft/agent/ScriptSecrecy.h"

#include "updraft/sealed_script/MachineCard.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "updraft/sealed_script/SealedOutput.h"

namespace updraft::agent {

using base::Json;
using sealed_script::MachineCard;
using sealed_script::ScriptSealer;
using sealed_script::SealedOutput;

bool ScriptSecrecy::load(const std::string &keyFile, std::string *why)
{
    if (m_mode == Encryption::Off) return true;
    if (m_key.load(keyFile, why)) m_box = sealed::SealedBox::keysFor(m_key.secretKey());
    return m_box.has_value();
}

Json ScriptSecrecy::record() const
{
    if (!m_box) return {};
    return Json().set("type", "machine_key").set("machine", m_machine).set("key", MachineCard::of(m_key, m_machine).toJson());
}

std::string ScriptSecrecy::open(fleet::Command *c, std::string *why) const
{
    if (c->action != fleet::CommandAction::RunScript) return {};
    if (c->sealedScript.empty()) return m_mode == Encryption::Required ? "clear-text" : "";
    if (!m_box) return "sealed-off";
    auto script = ScriptSealer::open(*c, m_machine, *m_box, why);
    if (!script) return "sealed-key";
    c->script = std::move(*script);
    return {};
}

void ScriptSecrecy::begin(const fleet::Command &c)
{
    m_command = c.sealedScript.empty() ? std::string() : c.id;
    m_sealTo = c.sealedScript.sealTo;
    m_seq = 0;
}

std::string ScriptSecrecy::seal(std::int64_t seq, const std::string &stream, const std::string &data)
{
    m_seq = seq;
    return SealedOutput::seal({m_command, m_machine, seq}, stream, data, m_sealTo, m_key);
}

} // namespace updraft::agent
