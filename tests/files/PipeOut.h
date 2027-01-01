// +--------------------------------------------------------------------------------------------------+
// | File:        PipeOut.h                                                                           |
// | Description: The class PipeOut                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Pipe.h"

using namespace updraft::files;

class PipeOut : public Courier::Outgoing
{
    using Got = Courier::Got;

public:
    explicit PipeOut(Pipe* pipe)
        : m_pipe(pipe)
    {}

    Got offer(const std::vector<Item>& items, std::string*) override
    {
        const std::lock_guard lock(m_pipe->lock);

        m_pipe->stand.items = items;
        m_pipe->stand.offered = true;
        return Got::Yes;
    }

    Got begin(std::size_t* item, std::uint64_t* at, std::string*) override;

    Got room(std::string*) override
    {
        const std::lock_guard lock(m_pipe->lock);

        return m_pipe->stand.pieces.size() < 8 ? Got::Yes : Got::Later;
    }

    void put(Piece piece) override
    {
        const std::lock_guard lock(m_pipe->lock);

        m_pipe->stand.pieces.push_back(std::move(piece));
    }

    void failed(const std::string&) override {}

    Got arrived(std::string*) override
    {
        const std::lock_guard lock(m_pipe->lock);

        return m_pipe->stand.pieces.empty() && !m_pipe->stand.asked ? Got::Yes : Got::Later;
    }

private:
    Pipe* m_pipe;
};
