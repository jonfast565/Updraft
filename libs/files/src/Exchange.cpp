#include "updraft/files/Exchange.h"

#include <algorithm>
#include <chrono>

namespace updraft::files
{

using M = Messages;

namespace
{

constexpr const char* kUnknown = "unknown";

} // namespace

// What both sides said of one operation.
struct Exchange::Way
{
    bool wanted = false; // the other side wants to hear what it is
    std::vector<Item> items;
    bool offered = false; // all of them
    std::size_t told = 0; // how many of ours the other side has

    std::uint32_t turn = 0;
    bool asked = false;
    std::uint32_t item = 0;
    std::uint64_t at = 0;

    std::deque<Piece> pieces;
    std::optional<std::string> took;
};

// What comes in.
class Exchange::In : public Courier::Incoming
{
public:
    In(Exchange* exchange, std::uint64_t op)
        : m_exchange(exchange),
          m_op(op)
    {}

    ~In() override
    {
        const Latch::Hold hold(m_exchange->m_latch);

        m_exchange->leave(m_op, !m_took);
    }

    Got items(std::vector<Item>* out, std::string* why) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        Way* way = m_exchange->find(m_op);

        if (!way)
        {
            return Got::Away;
        }

        if (way->took)
        {
            return ended(*way, why);
        }

        *out = way->offered ? way->items : std::vector<Item>();

        return way->offered ? Got::Yes : Got::Later;
    }

    void from(std::size_t item, std::uint64_t at) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        Way* way = m_exchange->find(m_op);

        if (!way)
        {
            return;
        }

        std::size_t dropped = 0;

        for (const Piece& piece : way->pieces)
        {
            dropped += piece.bytes.size();
        }

        way->pieces.clear();
        m_exchange->took(dropped);
        m_exchange->send(M::Go
        {
            m_op,
            ++way->turn,
            std::uint32_t(item),
            at
        });
    }

    Got next(Piece* piece, std::string* why) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        Way* way = m_exchange->find(m_op);

        if (!way || way->took)
        {
            return way ? ended(*way, why) : Got::Away;
        }

        if (way->pieces.empty())
        {
            return Got::Later;
        }

        *piece = std::move(way->pieces.front());

        way->pieces.pop_front();
        return Got::Yes;
    }

    void dealtWith(std::size_t bytes) override
    {
        const Latch::Hold hold(m_exchange->m_latch);

        m_exchange->took(bytes);
    }

    void finished(const std::string& code) override
    {
        const Latch::Hold hold(m_exchange->m_latch);

        m_took = true;

        if (!m_exchange->m_closed)
        {
            m_exchange->send(M::Took
            {
                m_op,
                code
            });
        }
    }

private:
    // The other side doesn't know it: another console, perhaps. Or it can't be had.
    static Got ended(const Way& way, std::string* why)
    {
        *why = *way.took;

        return *why == kUnknown ? Got::Away : Got::Failed;
    }

    Exchange* m_exchange;
    std::uint64_t m_op;
    bool m_took = false;
};

// What goes out.
class Exchange::Out : public Courier::Outgoing
{
public:
    Out(Exchange* exchange, std::uint64_t op)
        : m_exchange(exchange),
          m_op(op)
    {}

    ~Out() override
    {
        const Latch::Hold hold(m_exchange->m_latch);

        m_exchange->leave(m_op, !m_over);
    }

    Got offer(const std::vector<Item>& items, std::string* why) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        Way* way = m_exchange->find(m_op);

        if (const Got got = gone(way, why); got != Got::Yes)
        {
            return got;
        }

        while (way->wanted && way->told < items.size() && m_exchange->m_flow.room())
        {
            M::Offer part
            {
                m_op,
                false,
                {}
            };

            std::size_t size = 0;
            while (way->told < items.size() && part.items.size() < M::kRows && size < M::kPart)
            {
                size += items[way->told].path.size() + 24;
                part.items.push_back(items[way->told++]);
            }

            part.last = way->told == items.size();
            m_exchange->count(part);
        }

        return way->told == items.size() ? Got::Yes : Got::Later;
    }

    Got begin(std::size_t* item, std::uint64_t* at, std::string* why) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        Way* way = m_exchange->find(m_op);

        if (way && way->took && way->took->empty())
        {
            return Got::Later; // arrived() says so
        }

        if (const Got got = gone(way, why); got != Got::Yes)
        {
            return got;
        }

        if (!way->asked)
        {
            return Got::Later;
        }

        way->asked = false;

        *item = way->item;
        *at = way->at;

        return Got::Yes;
    }

    Got room(std::string* why) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        const Got got = gone(m_exchange->find(m_op), why);

        return got != Got::Yes ? got : m_exchange->m_flow.room() ? Got::Yes : Got::Later;
    }

    void put(Piece piece) override
    {
        const Latch::Hold hold(m_exchange->m_latch);

        if (Way* way = m_exchange->find(m_op))
        {
            m_exchange->count(M::Bytes
            {
                m_op,
                way->turn,
                std::move(piece)
            });
        }
    }

    void failed(const std::string& code) override
    {
        const Latch::Hold hold(m_exchange->m_latch);

        if (!m_over && !m_exchange->m_closed)
        {
            m_exchange->send(M::Took
            {
                m_op,
                code
            });
        }

        m_over = true;
    }

    Got arrived(std::string* why) override
    {
        const Latch::Hold hold(m_exchange->m_latch);
        Way* way = m_exchange->find(m_op);

        if (way && way->took && way->took->empty())
        {
            m_over = true;
            return Got::Yes;
        }

        const Got got = gone(way, why);

        return got == Got::Yes ? Got::Later : got;
    }

private:
    // Yes: it is still there.
    Got gone(const Way* way, std::string* why)
    {
        if (!way)
        {
            return Got::Away;
        }

        if (!way->took)
        {
            return Got::Yes;
        }

        *why = *way->took;

        m_over = true;
        return *why == kUnknown ? Got::Away : Got::Failed;
    }

    Exchange* m_exchange;
    std::uint64_t m_op;
    bool m_over = false;
};

Exchange::Exchange(Latch& latch, Events events)
    : m_latch(latch),
      m_events(std::move(events))
{}

Exchange::~Exchange() = default;

std::uint64_t Exchange::now()
{
    return std::uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

Exchange::Way* Exchange::find(std::uint64_t op)
{
    const auto it = m_ways.find(op);

    return m_closed || it == m_ways.end() ? nullptr : it->second.get();
}

Exchange::Way& Exchange::open(std::uint64_t op)
{
    auto& way = m_ways[op];

    if (!way)
    {
        way = std::make_unique<Way>();
    }

    return *way;
}

std::shared_ptr<Courier::Incoming> Exchange::incoming(const Operation& operation)
{
    const Latch::Hold hold(m_latch);

    if (m_closed)
    {
        return nullptr;
    }

    open(number(operation));
    send(M::Want
    {
        number(operation)
    });
    return std::make_shared<In>(this, number(operation));
}

std::shared_ptr<Courier::Outgoing> Exchange::outgoing(const Operation& operation)
{
    const Latch::Hold hold(m_latch);

    if (m_closed)
    {
        return nullptr;
    }

    open(number(operation));
    return std::make_shared<Out>(this, number(operation));
}

void Exchange::leave(std::uint64_t op, bool tell)
{
    if (const Way* way = find(op))
    {
        std::size_t held = 0;

        for (const Piece& piece : way->pieces)
        {
            held += piece.bytes.size();
        }

        took(held);
    }

    if (tell && !m_closed)
    {
        send(M::Stop
        {
            op
        });
    }

    m_ways.erase(op);
}

void Exchange::close()
{
    {
        const Latch::Hold hold(m_latch);

        m_closed = true;
    }

    m_events.wake();
}

bool Exchange::room()
{
    const Latch::Hold hold(m_latch);

    return m_flow.room() || m_closed;
}

void Exchange::say(const Wire::Any& message)
{
    const Latch::Hold hold(m_latch);

    if (!m_closed)
    {
        send(message);
    }
}

void Exchange::sendCounted(const Wire::Any& message)
{
    const Latch::Hold hold(m_latch);

    count(message);
}

void Exchange::tookCounted(std::size_t size)
{
    const Latch::Hold hold(m_latch);

    m_received += size;
    took(size);
}

void Exchange::send(const Wire::Any& m)
{
    m_events.send(Wire::encode(m));
}

void Exchange::count(const Wire::Any& m)
{
    const std::string plain = Wire::encode(m);
    const auto* bytes = std::get_if<M::Bytes>(&m);

    m_flow.sent(bytes ? bytes->piece.bytes.size() : plain.size(), now());
    m_events.send(plain);
}

void Exchange::took(std::size_t bytes)
{
    m_dealt += bytes;

    if (!m_closed && m_dealt != m_told && (m_dealt - m_told >= kAckEvery || m_dealt == m_received))
    {
        m_told = m_dealt;
        send(M::Ack
        {
            m_dealt
        });
    }
}

std::optional<bool> Exchange::received(const Wire::Any& message, std::size_t size)
{
    std::optional<bool> good;

    {
        const Latch::Hold hold(m_latch);

        const auto take = [&](const auto& m)
        {
            if constexpr (requires { on(m); })
            {
                good = on(m);
            }
        };

        if (std::holds_alternative<M::Offer>(message))
        {
            m_received += size;
            took(size);
        }

        std::visit(take, message);
    }

    if (good)
    {
        m_events.wake();
    }

    return good;
}

bool Exchange::on(const M::Want& m)
{
    if (m_ways.size() >= kWays)
    {
        return false;
    }

    Way& way = open(m.op);

    way.wanted = true;
    way.told = 0;

    way.took.reset();
    return true;
}

bool Exchange::on(const M::Offer& m)
{
    Way* way = find(m.op);

    if (!way)
    {
        return true; // it was given up here meanwhile
    }

    if (way->offered || way->items.size() + m.items.size() > Item::kMost)
    {
        return false;
    }

    way->items.insert(way->items.end(), m.items.begin(), m.items.end());
    way->offered = m.last;
    return true;
}

bool Exchange::on(const M::Go& m)
{
    if (Way* way = find(m.op))
    {
        way->turn = m.turn;
        way->asked = true;
        way->item = m.item;
        way->at = m.at;
    }

    return true;
}

bool Exchange::on(const M::Bytes& m)
{
    const std::size_t size = m.piece.bytes.size();
    Way* way = find(m.op);

    m_received += size;

    if (m_received - m_dealt > kHeld)
    {
        return false;
    }

    if (!way || way->turn != m.turn)
    {
        took(size);
        return true;
    }

    if (way->pieces.size() > kHeld / 1024)
    {
        return false; // empty ones without end
    }

    way->pieces.push_back(m.piece);
    return true;
}

bool Exchange::on(const M::Took& m)
{
    if (Way* way = find(m.op))
    {
        way->took = m.code;
    }

    return true;
}

// The other side has paused it, or doesn't know it: as if nobody were there for it.
bool Exchange::on(const M::Stop& m)
{
    if (m_ways.size() >= kWays)
    {
        return false;
    }

    Way& way = open(m.op); // it may come before this one has begun

    way.took = kUnknown;
    way.wanted = false;

    return true;
}

bool Exchange::on(const M::Ack& m)
{
    return m_flow.acked(m.total, now());
}

} // namespace updraft::files
