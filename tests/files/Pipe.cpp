#include "Pipe.h"

using namespace updraft::files;
using Got = Courier::Got;

namespace
{

class In : public Courier::Incoming
{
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

    Got next(Piece* piece, std::string*) override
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

    void dealtWith(std::size_t) override {}

private:
    Pipe* m_pipe;
};

class Out : public Courier::Outgoing
{
public:
    explicit Out(Pipe* pipe)
        : m_pipe(pipe)
    {}

    Got offer(const std::vector<Item>& items, std::string*) override
    {
        const std::lock_guard lock(m_pipe->lock);

        m_pipe->stand.items = items;
        m_pipe->stand.offered = true;
        return Got::Yes;
    }

    Got begin(std::size_t* item, std::uint64_t* at, std::string*) override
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

    Got arrived(std::string*) override
    {
        const std::lock_guard lock(m_pipe->lock);

        return m_pipe->stand.pieces.empty() && !m_pipe->stand.asked ? Got::Yes : Got::Later;
    }

private:
    Pipe* m_pipe;
};

} // namespace

std::shared_ptr<Courier::Incoming> Pipe::incoming(const Operation&)
{
    return std::make_shared<In>(this);
}

std::shared_ptr<Courier::Outgoing> Pipe::outgoing(const Operation&)
{
    return std::make_shared<Out>(this);
}
