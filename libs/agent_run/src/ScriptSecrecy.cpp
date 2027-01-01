#include "updraft/agent_run/ScriptSecrecy.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Sha256.h"
#include "updraft/fleet/SealedFileJob.h"
#include "updraft/fleet/SealedScript.h"

namespace updraft::agent
{

std::string ScriptSecrecy::open(fleet::Command* c, std::string* why) const
{
    const auto now = [this](std::string_view about, std::string_view letter)
    {
        return m_identity.open(about, letter);
    };

    if (c->action == fleet::CommandAction::FileJob)
    {
        return fleet::SealedFileJob::openIn(c, base::Platform::osName(base::Platform::currentOs()), now, why);
    }

    return fleet::SealedScript::openIn(c, now, why);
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

    const auto sign = [this](std::string_view text)
    {
        return m_identity.sign(DocumentKind::Output, text);
    };

    return SealedOutput::seal({ m_command, m_machine, seq }, stream, data, m_readers, sign, SealedLetter::random());
}

} // namespace updraft::agent
