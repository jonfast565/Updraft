// +--------------------------------------------------------------------------------------------------+
// | File:        In.h                                                                                |
// | Description: The class In                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Pipe.h"

using namespace updraft::files;

class In : public Courier::Incoming
{
    using Got = Courier::Got;

public:
    explicit In(Pipe* pipe)
        : m_pipe(pipe)
    {}

    Got items(std::vector<Item>* out, std::string*) override
    {
        const std::lock_guard lock(m_pipe->lock);

        *out = m_pipe->stand.items;

        return m_pipe->stand.offered ? Got::Yes : Got::Later;
    }

    void from(std::size_t item, std::uint64_t at) override
    {
        const std::lock_guard lock(m_pipe->lock);

        m_pipe->stand.pieces.clear();
        m_pipe->stand.asked = true;
        m_pipe->stand.item = m_pipe->lastFrom = item;
        m_pipe->stand.at = m_pipe->lastAt = at;
    }

    Got next(Piece* piece, std::string*) override;

    void dealtWith(std::size_t) override {}

    void finished(const std::string&) override {}

private:
    Pipe* m_pipe;
};
