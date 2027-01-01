#include "updraft/files/ParcelOut.h"

#include <algorithm>

namespace updraft::files
{

using Got = Courier::Got;

namespace
{

constexpr int kTries = 3;
constexpr std::size_t kMostPlain = 512 * 1024;

} // namespace

ParcelOut::ParcelOut(To to)
    : m_to(std::move(to))
{}

Got ParcelOut::state(std::string* why) const
{
    if (!m_failed.empty())
    {
        *why = m_failed;

        return Got::Failed;
    }

    return m_away ? Got::Away : Got::Yes;
}

Got ParcelOut::offer(const std::vector<Item>& items, std::string* why)
{
    {
        const Latch::Hold hold(*m_to.latch);

        if (const Got got = state(why); got != Got::Yes || m_parcel)
        {
            return got != Got::Yes ? got : m_begun ? Got::Yes : Got::Later;
        }

        m_parcel = Parcel::pack(items);

        if (m_parcel->list().size() > Parcel::kMaxList)
        {
            m_failed = *why = "too-many";
            return Got::Failed;
        }

        m_lock = m_to.lock(m_parcel->list());
        m_asked = true;
    }

    const auto answered = [weak = weak_from_this()](const Shelf::Answer& answer)
    {
        if (const auto self = weak.lock())
        {
            self->began(answer);
        }
    };

    m_to.shelf->begin(m_parcel->locked(), m_lock.letter, answered);

    const Latch::Hold hold(*m_to.latch);

    return m_begun ? Got::Yes : Got::Later;
}

bool ParcelOut::went(const Shelf::Answer& answer)
{
    if (answer.status == 200 || answer.status == 409)
    {
        return true;
    }

    // 507: there is no room on the shelf, which may be otherwise later
    m_away = answer.status == 0 || answer.status >= 500 || answer.status == 429;

    if (!m_away)
    {
        m_failed = answer.code.empty() ? "refused" : answer.code;
    }

    return false;
}

void ParcelOut::startAt(std::uint64_t chunk)
{
    const std::uint64_t at = chunk * Parcel::kPlain;

    m_have = m_next = m_boxAt = chunk;
    m_box.clear();
    m_zeros = 0;
    m_mark.clear();
    m_plain = at < m_parcel->list().size() ? m_parcel->list().substr(std::size_t(at)) : "";
    m_given = m_parcel->spot(std::min(at, m_parcel->plain())).at;
    m_from = true;
}

void ParcelOut::began(const Shelf::Answer& answer)
{
    {
        const Latch::Hold hold(*m_to.latch);

        m_asked = false;

        if (went(answer))
        {
            m_begun = true;
            startAt(std::min(answer.have, Parcel::chunks(m_parcel->locked())));
        }
    }

    if (m_to.wake)
    {
        m_to.wake();
    }
}

Got ParcelOut::begin(std::size_t* item, std::uint64_t* at, std::string* why)
{
    const Latch::Hold hold(*m_to.latch);

    if (const Got got = state(why); got != Got::Yes)
    {
        return got;
    }

    if (!m_from)
    {
        return Got::Later;
    }

    const Parcel::Spot spot = m_parcel->spot(std::min(m_next * Parcel::kPlain, m_parcel->plain()));

    m_from = false;

    *item = spot.item;
    *at = spot.at;

    return Got::Yes;
}

bool ParcelOut::full() const
{
    return m_plain.size() >= kMostPlain || m_zeros > 0 || !m_mark.empty();
}

// Locks what is there, as far as the box has room.
void ParcelOut::fill()
{
    const std::uint64_t size = m_parcel->locked();
    const std::uint64_t all = Parcel::chunks(size);
    while (m_next < all && m_box.size() < m_to.atOnce * Parcel::kLocked)
    {
        const std::uint64_t left = m_parcel->plain() - m_next * Parcel::kPlain;
        const std::size_t want = std::size_t(std::min<std::uint64_t>(Parcel::kPlain, left));

        while (m_plain.size() < want && (m_zeros > 0 || !m_mark.empty()))
        {
            const std::size_t zeros = std::size_t(std::min<std::uint64_t>(m_zeros, want - m_plain.size()));

            m_plain.append(zeros, '\0');
            m_zeros -= zeros;

            if (m_zeros == 0)
            {
                m_plain += m_mark;
                m_mark.clear();
            }
        }

        if (m_plain.size() < want)
        {
            return;
        }

        m_box += Parcel::lock(std::string_view(m_plain).substr(0, want), m_next, size, m_lock.key);
        m_plain.erase(0, want);
        ++m_next;
    }
}

void ParcelOut::pump()
{
    std::string box;
    std::uint64_t at = 0;

    {
        const Latch::Hold hold(*m_to.latch);

        if (!m_parcel || !m_begun || m_asked || m_away || !m_failed.empty())
        {
            return;
        }

        fill();

        const bool enough =
            m_box.size() >= m_to.atOnce * Parcel::kLocked || m_next == Parcel::chunks(m_parcel->locked());
        if (m_box.empty() || !enough)
        {
            return;
        }

        m_asked = true;
        box = m_box;
        at = m_boxAt;
    }

    const auto answered = [weak = weak_from_this()](const Shelf::Answer& answer)
    {
        if (const auto self = weak.lock())
        {
            self->stored(answer);
        }
    };

    m_to.shelf->put(at, std::move(box), answered);
}

void ParcelOut::stored(const Shelf::Answer& answer)
{
    {
        const Latch::Hold hold(*m_to.latch);

        const bool lost = answer.status == 0 || answer.status >= 500;

        m_asked = false;

        if (lost && ++m_tries < kTries)
        {
            // the same once more, with the next pump
        }
        else if (went(answer))
        {
            m_tries = 0;

            if (answer.have == m_next)
            {
                m_have = m_boxAt = m_next;
                m_box.clear();
            }
            else
            {
                startAt(std::min(answer.have, Parcel::chunks(m_parcel->locked()))); // it has another part of it
            }
        }
    }

    pump();

    if (m_to.wake)
    {
        m_to.wake();
    }
}

Got ParcelOut::room(std::string* why)
{
    pump();

    const Latch::Hold hold(*m_to.latch);
    const Got got = state(why);

    return got != Got::Yes ? got : full() ? Got::Later : Got::Yes;
}

void ParcelOut::put(Piece piece)
{
    {
        const Latch::Hold hold(*m_to.latch);

        if (m_from)
        {
            return; // it is to begin elsewhere, and hears so next
        }

        const std::uint64_t size = m_parcel->items()[piece.item].size;

        m_plain += piece.bytes;
        m_given += piece.bytes.size();

        if (piece.last)
        {
            m_zeros = size - std::min(size, m_given);
            m_mark = std::string(1, Parcel::mark(piece.code.empty() && m_zeros > 0 ? "failed" : piece.code));
            m_given = 0;

            if (m_zeros == 0)
            {
                m_plain += m_mark;
                m_mark.clear();
            }
        }
    }

    pump();
}

Got ParcelOut::arrived(std::string* why)
{
    pump();

    const Latch::Hold hold(*m_to.latch);

    if (const Got got = state(why); got != Got::Yes)
    {
        return got;
    }

    return !m_from && m_have == Parcel::chunks(m_parcel->locked()) ? Got::Yes : Got::Later;
}

} // namespace updraft::files
