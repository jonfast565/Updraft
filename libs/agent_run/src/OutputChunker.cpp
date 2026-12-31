#include "updraft/agent_run/OutputChunker.h"

#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::agent
{

// The length of `s` without an unfinished UTF-8 sequence at its end, so a chunk never splits a character.
std::size_t OutputChunker::completeUtf8(std::string_view s)
{
    std::size_t i = s.size();
    std::size_t back = 0;

    while (i > 0 && back < 4 && (static_cast<unsigned char>(s[i - 1]) & 0xC0) == 0x80)
    {
        --i;
        ++back;
    }

    if (i == 0)
    {
        return s.size();
    }

    const unsigned char lead = static_cast<unsigned char>(s[i - 1]);
    const std::size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;

    return need > back + 1 ? i - 1 : s.size();
}

void OutputChunker::add(std::string_view stream, std::string_view data)
{
    const std::int64_t room = std::max<std::int64_t>(0, std::int64_t(m_o.maxOutput) - m_bytes);

    m_bytes += std::int64_t(data.size());

    const std::string_view kept = data.substr(0, std::size_t(std::min<std::int64_t>(room, std::int64_t(data.size()))));

    if (kept.empty())
    {
        return;
    }

    if (m_stream != stream)
    {
        finish(); // a chunk holds one stream
    }

    m_stream = std::string(stream);
    m_pending.append(kept);
    m_captured.append(kept);

    while (m_pending.size() >= m_o.chunkBytes)
    {
        flush();
    }
}

void OutputChunker::tick()
{
    if (!m_pending.empty() && Clock::now() - m_started >= std::chrono::milliseconds(m_o.flushMs))
    {
        flush();
    }
}

void OutputChunker::finish()
{
    while (!m_pending.empty())
    {
        flush();
    }
}

// Hands over up to chunkBytes, holding back a character cut in half unless that is all there is.
void OutputChunker::flush()
{
    m_started = Clock::now();

    if (m_pending.empty())
    {
        return;
    }

    std::size_t n = std::min(m_pending.size(), m_o.chunkBytes);

    const std::size_t whole = completeUtf8(std::string_view(m_pending).substr(0, n));
    if (whole > 0)
    {
        n = whole;
    }

    ScriptChunk chunk{ ++m_seq, m_stream, base::Text::sanitizeUtf8(std::string_view(m_pending).substr(0, n)) };

    m_pending.erase(0, n);

    if (m_o.onChunk)
    {
        m_o.onChunk(std::move(chunk));
    }
}

} // namespace updraft::agent
