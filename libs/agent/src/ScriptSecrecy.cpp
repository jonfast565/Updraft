#include "updraft/agent/ScriptSecrecy.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/SealedScript.h"

namespace updraft::agent
{

std::string ScriptSecrecy::open(fleet::Command* c, std::string* why) const
{
    return fleet::SealedScript::openIn(
        c,
        [this](std::string_view about, std::string_view letter)
        {
            return m_identity.open(about, letter);
        },
        why);
}

void ScriptSecrecy::begin(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    m_command = c.id;
    m_readers = by.keys();
    m_seq = 0;
}

std::string ScriptSecrecy::seal(std::int64_t seq, const std::string& stream, const std::string& data)
{
    m_seq = seq;
    return SealedOutput::seal(
        { m_command, m_machine, seq }, stream, data, m_readers,
        [this](std::string_view text)
        {
            return m_identity.sign(DocumentKind::Output, text);
        },
        SealedLetter::random());
}

} // namespace updraft::agent
