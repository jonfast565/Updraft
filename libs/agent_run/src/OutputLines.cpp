#include "OutputLines.h"

#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/base/Text.h"

namespace updraft::agent
{

void OutputLines::add(std::string_view b)
{
    m_pending.append(b);
    m_tail.append(b);

    if (m_tail.size() > ExternalInstaller::kMaxCapture)
    {
        m_tail.erase(0, m_tail.size() - ExternalInstaller::kMaxCapture);
    }

    for (std::size_t nl; (nl = m_pending.find('\n')) != std::string::npos; m_pending.erase(0, nl + 1))
    {
        if (m_host.line)
        {
            m_host.line(base::Text::leftUtf16(
                base::Text::trimmedUnicode(base::Text::sanitizeUtf8(m_pending.substr(0, nl))), 400));
        }
    }

    if (m_pending.size() > 4096)
    {
        m_pending.clear(); // a line with no end: not worth keeping
    }
}

} // namespace updraft::agent
