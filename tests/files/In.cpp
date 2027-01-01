#include "In.h"

using namespace updraft::files;

In::Got In::next(Piece* piece, std::string*)
{
    const std::lock_guard lock(m_pipe->lock);

    if (m_pipe->breakAfter == 0)
    {
        return Got::Away;
    }

    if (m_pipe->stand.asked || m_pipe->stand.pieces.empty())
    {
        return Got::Later;
    }

    *piece = std::move(m_pipe->stand.pieces.front());

    m_pipe->stand.pieces.pop_front();
    m_pipe->breakAfter -= m_pipe->breakAfter > 0 ? 1 : 0;

    if (m_pipe->spoil && !piece->bytes.empty())
    {
        piece->bytes[0] = char(piece->bytes[0] ^ 1);
    }

    return Got::Yes;
}
