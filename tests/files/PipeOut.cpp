#include "PipeOut.h"

PipeOut::Got PipeOut::begin(std::size_t* item, std::uint64_t* at, std::string*)
{
    const std::lock_guard lock(m_pipe->lock);

    if (!m_pipe->stand.asked)
    {
        return Got::Later;
    }

    m_pipe->stand.asked = false;

    *item = m_pipe->stand.item;
    *at = m_pipe->stand.at;

    return Got::Yes;
}
