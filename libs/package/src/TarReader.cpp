#include "updraft/package/TarReader.h"

#include "TarFormat.h"
#include "updraft/package/TarEntry.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace updraft::pkg
{

using base::Error;
using quint64 = std::uint64_t;
using qint64 = std::int64_t;

bool TarReader::allZero(const char* b)
{
    for (int i = 0; i < TarFormat::kBlock; ++i)
    {
        if (b[i])
        {
            return false;
        }
    }

    return true;
}

// Strict octal: digits (with optional leading spaces and trailing NUL/space). Returns false on anything else
// (base-256 extensions and negative numbers are refused).
bool TarReader::parseOctal(const char* p, int n, quint64* out)
{
    int i = 0;

    while (i < n && p[i] == ' ')
    {
        ++i;
    }

    quint64 v = 0;
    int digits = 0;

    for (; i < n && p[i] >= '0' && p[i] <= '7'; ++i, ++digits)
    {
        if (v > (std::numeric_limits<quint64>::max() >> 3))
        {
            return false;
        }

        v = (v << 3) | quint64(p[i] - '0');
    }

    if (digits == 0)
    {
        return false;
    }

    for (; i < n; ++i)
    {
        if (p[i] != '\0' && p[i] != ' ')
        {
            return false;
        }
    }

    *out = v;
    return true;
}

std::string TarReader::field(const char* p, int n)
{
    int len = 0;

    while (len < n && p[len])
    {
        ++len;
    }

    return std::string(p, size_t(len));
}

std::optional<Error> TarReader::block(const char* b)
{
    if (allZero(b))
    {
        if (++m_zeroBlocks >= 2)
        {
            m_end = true;
        }

        return std::nullopt;
    }

    if (m_zeroBlocks == 1)
    {
        return Error(Error::Kind::Parse, "corrupt archive: a lone zero block");
    }

    m_zeroBlocks = 0;

    quint64 stored = 0;
    if (!parseOctal(b + 148, 8, &stored) || stored != TarFormat::sumHeader(b))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad header checksum");
    }

    if (memcmp(b + 257, "ustar", 5) != 0)
    {
        return Error(Error::Kind::Parse, "unsupported archive format (not POSIX ustar)");
    }

    TarEntry entry;
    entry.type = b[156] == '\0' ? '0' : b[156];
    const std::string name = field(b, 100);
    const std::string prefix = field(b + 345, 155);
    entry.path = prefix.empty() ? name : prefix + '/' + name;

    if (!entry.path.empty() && entry.path.back() == '/')
    {
        entry.path.pop_back();
    }

    quint64 mode = 0;
    quint64 size = 0;

    if (!parseOctal(b + 100, 8, &mode))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad mode field");
    }

    if (!parseOctal(b + 124, 12, &size))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad size field (large-file extensions are not supported)");
    }

    entry.mode = int(mode & 07777);
    entry.linkName = field(b + 157, 100);

    if (entry.type != '0' && entry.type != '5')
    {
        const char t = entry.type;
        const char* kind = t == '1'                 ? "hard link"
                           : t == '2'               ? "symbolic link"
                           : (t == 'x' || t == 'g') ? "pax extended header"
                           : (t == 'L' || t == 'K') ? "GNU long-name extension"
                           : (t == '3' || t == '4') ? "device node"
                           : t == '6'               ? "FIFO"
                                                    : "special";
        return Error(Error::Kind::Parse, "unsupported archive entry '" + entry.path + "' (" + kind + ")");
    }

    if (entry.type == '5')
    {
        size = 0;
    }

    if (size > quint64(std::numeric_limits<qint64>::max() / 2))
    {
        return Error(Error::Kind::Parse, "corrupt archive: absurd entry size");
    }

    entry.size = qint64(size);

    if (m_h.onEntry && !m_h.onEntry(entry))
    {
        return m_failure.value_or(Error(Error::Kind::Parse, "entry refused"));
    }

    m_dataLeft = entry.size;
    m_padLeft = entry.size ? (TarFormat::kBlock - entry.size % TarFormat::kBlock) % TarFormat::kBlock : 0;

    if (m_dataLeft == 0 && m_h.onEntryEnd && !m_h.onEntryEnd())
    {
        return m_failure.value_or(Error(Error::Kind::Parse, "entry refused"));
    }

    return std::nullopt;
}

std::optional<Error> TarReader::feed(const char* data, qint64 size)
{
    if (m_failure)
    {
        return m_failure;
    }

    qint64 pos = 0;
    while (pos < size)
    {
        if (m_end)
        {
            // Anything after the end marker must be zero padding (compressors/tar tools pad to 10 KiB).
            for (; pos < size; ++pos)
            {
                if (data[pos])
                {
                    return Error(Error::Kind::Parse, "unexpected data after the end of the archive");
                }
            }

            break;
        }

        if (m_dataLeft > 0)
        {
            const qint64 n = std::min(m_dataLeft, size - pos);

            if (m_h.onData && !m_h.onData(data + pos, n))
            {
                return m_failure.value_or(Error(Error::Kind::Parse, "entry data refused"));
            }

            m_dataLeft -= n;
            pos += n;

            if (m_dataLeft == 0 && m_padLeft == 0 && m_h.onEntryEnd && !m_h.onEntryEnd())
            {
                return m_failure.value_or(Error(Error::Kind::Parse, "entry refused"));
            }

            continue;
        }

        if (m_padLeft > 0)
        {
            const qint64 n = std::min(m_padLeft, size - pos);
            m_padLeft -= n;
            pos += n;

            if (m_padLeft == 0 && m_h.onEntryEnd && !m_h.onEntryEnd())
            {
                return m_failure.value_or(Error(Error::Kind::Parse, "entry refused"));
            }

            continue;
        }

        const qint64 need = TarFormat::kBlock - qint64(m_buf.size());
        const qint64 n = std::min(need, size - pos);
        m_buf.append(data + pos, size_t(n));
        pos += n;

        if (m_buf.size() != size_t(TarFormat::kBlock))
        {
            continue;
        }

        const auto err = block(m_buf.data());
        m_buf.clear();

        if (err)
        {
            m_failure = err;
            return err;
        }
    }

    return std::nullopt;
}

std::optional<Error> TarReader::finish()
{
    if (m_failure)
    {
        return m_failure;
    }

    if (m_dataLeft > 0 || m_padLeft > 0 || !m_buf.empty())
    {
        return Error(Error::Kind::Parse, "archive is truncated");
    }

    if (!m_end)
    {
        return Error(Error::Kind::Parse, "archive is truncated (missing end marker)");
    }

    return std::nullopt;
}

} // namespace updraft::pkg
