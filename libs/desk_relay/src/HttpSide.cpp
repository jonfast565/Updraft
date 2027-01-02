#include "HttpSide.h"

#include "Side.h"
#include "updraft/live/EventReader.h"

#include <algorithm>
#include <utility>

namespace updraft::desk_relay
{

using live::Parcel;

namespace
{

const http::Headers kPlain =
{
    {
        "Content-Type",
        "application/json"
    },
    {
        "Cache-Control",
        "no-store"
    }
};

const http::Headers kEvents =
{
    {
        "Content-Type",
        "text/event-stream"
    },
    {
        "Cache-Control",
        "no-store, no-transform"
    },
    {
        "X-Accel-Buffering",
        "no"
    }
};

}

HttpSide::~HttpSide()
{
    answerUp();

    if (m_poll)
    {
        m_poll->send(200, next().dump(), kPlain);
    }

    if (m_stream)
    {
        m_stream->close();
    }

    hang("over");
}

// False: it claims to have what it was never sent.
bool HttpSide::confirmed(std::uint64_t ack)
{
    if (ack > m_most)
    {
        return false;
    }

    for (; m_first < ack; ++m_first)
    {
        const std::size_t size = m_out.front()->size();

        m_bytes -= size;

        if (m_first < m_next)
        {
            m_unconfirmed -= size;
        }
        else
        {
            m_next = m_first + 1;
        }

        m_out.pop_front();
    }

    return true;
}

void HttpSide::take(const http::ResponderPtr& s, Parcel p)
{
    m_seen = Clock::now();

    if (!confirmed(p.ack))
    {
        return s->sendJson(400, base::Json().set("ok", false).set("message", "bad ack"));
    }

    if (carried())
    {
        hang("replaced"); // the client went back to requests
    }

    answerUp(); // an earlier request: this one has its messages again
    m_in.clear();
    m_up = s;
    m_upSince = m_seen;

    if (p.from > m_taken)
    {
        return answerUp();
    }

    const auto had = std::size_t(std::min<std::uint64_t>(m_taken - p.from, p.messages.size()));
    for (std::size_t i = had; i < p.messages.size(); ++i)
    {
        m_in.push_back(std::make_shared<const std::string>(std::move(p.messages[i])));
    }

    m_bye = !p.over.empty();
    progress();
    flush();
}

void HttpSide::progress()
{
    if (!m_up && !carried())
    {
        return;
    }

    while (m_over.empty() && !m_in.empty() && m_pass(m_in.front()))
    {
        m_in.pop_front();
        ++m_taken;
    }

    if (m_in.empty() || !m_over.empty())
    {
        answerUp();
    }
}

void HttpSide::answerUp()
{
    const auto before = std::exchange(m_up, nullptr);

    if (!before)
    {
        return;
    }

    Parcel parcel;
    parcel.ack = m_taken;

    before->send(200, parcel.dump(), kPlain);
}

void HttpSide::again()
{
    if (const auto old = std::exchange(m_poll, nullptr))
    {
        old->abort();
    }

    if (const auto old = std::exchange(m_stream, nullptr))
    {
        old->close();
    }

    m_next = m_first;
    m_unconfirmed = 0;
}

void HttpSide::offer(std::shared_ptr<http::WebSocket> socket, LineProof proof, int id)
{
    hang("replaced");
    m_line.emplace(Line
    {
        std::move(socket),
        std::move(proof),
        id,
        Clock::now()
    });
    m_line->socket->send(std::make_shared<const std::string>(m_line->proof.proof()));
}

void HttpSide::hang(const char* why)
{
    if (m_line)
    {
        m_line->socket->close(why);
        m_line.reset();
    }
}

void HttpSide::lost(int id)
{
    if (m_line && m_line->id == id)
    {
        m_line.reset();
    }
}

void HttpSide::say(const Parcel& p)
{
    m_told = p.ack;
    m_line->socket->send(std::make_shared<const std::string>(m_line->proof.message(p.pack())));
}

void HttpSide::heard(int id, const Message& frame)
{
    if (!m_line || m_line->id != id)
    {
        return;
    }

    m_seen = Clock::now();

    switch (m_line->proof.take(*frame))
    {
    case LineProof::Got::Proof:
        m_line->proven = m_seen;
        return m_line->socket->send(std::make_shared<const std::string>(m_line->proof.proof()));
    case LineProof::Got::Wrong:
        return hang("unproven");
    case LineProof::Got::Message:
        break;
    }

    auto parcel = Parcel::unpack(LineProof::within(*frame));
    if (!parcel || !takeFrom(std::move(*parcel)))
    {
        hang("malformed");
    }
}

// False: it is out of step, and single requests have to go on from what both are sure of.
bool HttpSide::takeFrom(Parcel p)
{
    if (!confirmed(p.ack))
    {
        return false;
    }

    if (!std::exchange(m_line->up, true))
    {
        m_in.clear(); // of the last request: it was not told that they arrived
        answerUp();
        again();
    }

    const std::uint64_t have = m_taken + m_in.size();

    if (p.from > have)
    {
        return false;
    }

    std::size_t held = 0;

    for (const Message& m : m_in)
    {
        held += m->size();
    }

    for (std::size_t i = std::size_t(std::min<std::uint64_t>(have - p.from, p.messages.size())); i < p.messages.size();
         ++i)
    {
        held += p.messages[i].size();
        m_in.push_back(std::make_shared<const std::string>(std::move(p.messages[i])));
    }

    m_bye = m_bye || !p.over.empty();
    progress();
    flush();

    return held <= kHeldMost;
}

void HttpSide::give(const http::ResponderPtr& s, const Parcel& p, bool stream, std::chrono::milliseconds hold)
{
    m_hold = hold;
    m_seen = Clock::now();

    if (!confirmed(p.ack))
    {
        return s->sendJson(400, base::Json().set("ok", false).set("message", "bad ack"));
    }

    again();

    if (std::exchange(m_streams, stream) != stream)
    {
        m_greeted = false; // another way of asking: it waits for a first word
    }

    m_said = m_pollSince = m_seen;

    if (!stream)
    {
        m_poll = s;
        return flush();
    }

    m_stream = s->stream(200, kEvents);

    if (!m_stream)
    {
        return s->sendJson(406, base::Json().set("ok", false).set("message", "no streams here"));
    }

    Parcel first; // the first word: a proxy that keeps it back is found out by its absence
    first.from = m_first;
    first.carries = true;

    m_stream->send(live::EventReader::event(first.dump()));
    m_greeted = true;
    flush();
}

void HttpSide::send(const Message& m)
{
    m_out.push_back(m);
    m_bytes += m->size();
    flush();
}

Parcel HttpSide::next()
{
    Parcel parcel;
    parcel.from = m_next;
    parcel.ack = m_taken;
    parcel.carries = true;

    for (std::size_t size = 0; !allSent(); ++m_next)
    {
        const Message& message = m_out[std::size_t(m_next - m_first)];

        size += message->size();

        if ((!parcel.messages.empty() && size > Parcel::kBatch) || parcel.messages.size() >= Parcel::kMaxMessages)
        {
            break;
        }

        m_unconfirmed += message->size();
        parcel.messages.push_back(*message);
    }

    m_most = std::max(m_most, m_next);

    if (allSent() && !m_over.empty())
    {
        parcel.over = m_over;
        m_toldOver = true;
    }

    m_said = Clock::now();
    return parcel;
}

void HttpSide::flush()
{
    if (m_poll && (!m_greeted || !allSent() || !m_over.empty()))
    {
        m_greeted = true;
        std::exchange(m_poll, nullptr)->send(200, next().dump(), kPlain);
    }

    if (carried())
    {
        while (!allSent() && m_unconfirmed < kWindow)
        {
            say(next());
        }

        if (m_told != m_taken || (!m_over.empty() && !m_toldOver && allSent()))
        {
            say(next());
        }
    }

    if (!m_stream)
    {
        return;
    }

    while (!allSent() && m_unconfirmed < kWindow)
    {
        m_stream->send(live::EventReader::event(next().dump()));
    }

    if (m_over.empty() || !allSent())
    {
        return;
    }

    if (!m_toldOver)
    {
        m_stream->send(live::EventReader::event(next().dump()));
    }

    std::exchange(m_stream, nullptr)->close();
}

void HttpSide::close(const std::string& why)
{
    m_over = why.empty() ? "over" : why;
    progress();
    flush();
}

void HttpSide::tick(Clock::time_point now)
{
    if (m_up && now - m_upSince >= (m_bye ? std::chrono::seconds(1) : kHold))
    {
        m_in.clear(); // they come again
        answerUp();
    }

    if (m_poll && now - m_pollSince >= m_hold)
    {
        std::exchange(m_poll, nullptr)->send(200, next().dump(), kPlain);
    }

    if (m_line && now - m_line->proven > std::chrono::milliseconds(LineProof::kMissing))
    {
        hang("unproven");
    }

    if (!m_stream || now - m_said < kBeat)
    {
        return;
    }

    m_said = now;
    m_stream->send(live::EventReader::beat());
}

} // namespace updraft::desk_relay
