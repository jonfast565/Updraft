#include "updraft/files/ParcelIn.h"

#include <algorithm>

namespace updraft::files
{

using Got = Courier::Got;

namespace
{

constexpr int kTries = 3;

} // namespace

ParcelIn::ParcelIn(From from)
    : m_from(std::move(from))
{
    if (!Parcel::possible(m_from.size))
    {
        m_failed = "protocol";
    }
}

Got ParcelIn::waiting(std::string* why)
{
    std::uint64_t chunk = 0;
    std::size_t count = 0;

    {
        const Latch::Hold hold(*m_from.latch);

        if (!m_failed.empty())
        {
            *why = m_failed;

            return Got::Failed;
        }

        if (m_away)
        {
            return Got::Away;
        }

        const std::uint64_t all = Parcel::chunks(m_from.size);

        if (m_asked || m_chunk >= all)
        {
            // all of it is here, and somebody still wants more
            *why = m_asked ? "" : "protocol";

            return m_asked ? Got::Later : Got::Failed;
        }

        m_asked = true;
        chunk = m_chunk;
        count = std::size_t(std::min<std::uint64_t>(m_from.atOnce, all - m_chunk));
    }

    ask(chunk, count);
    return Got::Later;
}

void ParcelIn::ask(std::uint64_t chunk, std::size_t count)
{
    unsigned round = 0;

    {
        const Latch::Hold hold(*m_from.latch);

        round = m_round;
    }

    auto came = [weak = weak_from_this(), chunk, count, round](const Shelf::Answer& answer)
    {
        const auto self = weak.lock();

        if (!self)
        {
            return;
        }

        bool mine = false;

        {
            const Latch::Hold hold(*self->m_from.latch);

            mine = self->m_round == round;
        }

        if (mine)
        {
            self->came(chunk, count, answer);
        }
    };

    m_from.shelf->get(chunk, count, std::move(came));
}

void ParcelIn::came(std::uint64_t chunk, std::size_t count, const Shelf::Answer& answer)
{
    const bool lost = answer.status == 0 || answer.status >= 500 || answer.status == 429 || answer.status == 409;
    bool again = false;

    {
        const Latch::Hold hold(*m_from.latch);

        again = lost && answer.status != 409 && ++m_tries < kTries;
        m_asked = again;

        if (lost)
        {
            m_away = !again;
        }
        else if (answer.status != 200)
        {
            m_failed = answer.code.empty() ? "not-kept" : answer.code;
        }
        else
        {
            m_tries = 0;
            take(chunk, answer.bytes);
        }
    }

    if (again)
    {
        return ask(chunk, count);
    }

    if (m_from.wake)
    {
        m_from.wake();
    }
}

void ParcelIn::take(std::uint64_t chunk, std::string_view locked)
{
    m_failed = locked.empty() ? "protocol" : "";

    while (!locked.empty())
    {
        const std::string_view box = locked.substr(0, Parcel::kLocked);
        const auto plain = Parcel::unlock(box, chunk, m_from.size, m_from.key);

        if (!plain)
        {
            m_failed = "hash";
            return;
        }

        const std::size_t skip = std::size_t(std::min<std::uint64_t>(m_skip, plain->size()));

        m_plain.append(*plain, skip);
        m_skip -= skip;
        locked.remove_prefix(box.size());
        m_chunk = ++chunk;
    }
}

Got ParcelIn::items(std::vector<Item>* out, std::string* why)
{
    {
        const Latch::Hold hold(*m_from.latch);

        if (m_failed.empty() && !m_parcel)
        {
            m_parcel = Parcel::unpack(m_plain, &m_failed);
        }

        if (m_parcel && m_parcel->locked() != m_from.size)
        {
            m_failed = "protocol";
        }

        if (m_parcel && m_failed.empty())
        {
            *out = m_parcel->items();

            return Got::Yes;
        }
    }

    return waiting(why);
}

void ParcelIn::from(std::size_t item, std::uint64_t at)
{
    const Latch::Hold hold(*m_from.latch);

    const std::uint64_t to = m_parcel->start(item) + at;

    if (to >= m_at && to - m_at <= m_plain.size())
    {
        m_plain.erase(0, std::size_t(to - m_at)); // it is here already
        m_at = to;
        return;
    }

    ++m_round;
    m_asked = false;
    m_plain.clear();
    m_at = to;
    m_chunk = to / Parcel::kPlain;
    m_skip = to % Parcel::kPlain;
}

bool ParcelIn::give(Piece* piece)
{
    const Latch::Hold hold(*m_from.latch);

    if (m_plain.empty() || !m_failed.empty())
    {
        return false;
    }

    const Parcel::Spot spot = m_parcel->spot(m_at);

    if (spot.list || spot.item >= m_parcel->items().size())
    {
        m_failed = "protocol"; // nobody asks for that
        return false;
    }

    const std::uint64_t left = m_parcel->items()[spot.item].size - spot.at;

    piece->item = std::uint32_t(spot.item);
    piece->bytes = m_plain.substr(0, std::size_t(std::min<std::uint64_t>(left, Piece::kMost)));
    m_plain.erase(0, piece->bytes.size());
    m_at += piece->bytes.size();

    if (left == piece->bytes.size() && !m_plain.empty())
    {
        piece->last = true;
        piece->code = Parcel::codeOf(m_plain.front());
        m_plain.erase(0, 1);
        ++m_at;
    }

    return piece->last || !piece->bytes.empty();
}

Got ParcelIn::next(Piece* piece, std::string* why)
{
    *piece = {};
    if (give(piece))
    {
        return Got::Yes;
    }

    return waiting(why);
}

void ParcelIn::finished(const std::string& /*code*/)
{
    const Latch::Hold hold(*m_from.latch);

    ++m_round;
    m_plain.clear();
}

} // namespace updraft::files
