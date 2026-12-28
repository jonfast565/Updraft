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

    TarEntry entry;

    if (auto err = readHeader(b, &entry))
    {
        return err;
    }

    if (m_h.onEntry && !m_h.onEntry(entry))
    {
        return m_failure.value_or(Error(Error::Kind::Parse, "entry refused"));
    }

    m_dataLeft = entry.size;
    m_padLeft = entry.size ? (TarFormat::kBlock - entry.size % TarFormat::kBlock) % TarFormat::kBlock : 0;

    if (m_dataLeft == 0)
    {
        return endEntry();
    }

    return std::nullopt;
}

std::optional<Error> TarReader::readHeader(const char* b, TarEntry* entry)
{
    quint64 stored = 0;
    if (!parseOctal(b + 148, 8, &stored) || stored != TarFormat::sumHeader(b))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad header checksum");
    }

    if (memcmp(b + 257, "ustar", 5) != 0)
    {
        return Error(Error::Kind::Parse, "unsupported archive format (not POSIX ustar)");
    }

    entry->type = b[156] == '\0' ? '0' : b[156];

    const std::string name = field(b, 100);
    const std::string prefix = field(b + 345, 155);

    entry->path = prefix.empty() ? name : prefix + '/' + name;

    if (!entry->path.empty() && entry->path.back() == '/')
    {
        entry->path.pop_back();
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

    entry->mode = int(mode & 07777);
    entry->linkName = field(b + 157, 100);

    if (entry->type != '0' && entry->type != '5')
    {
        return Error(Error::Kind::Parse,
                     "unsupported archive entry '" + entry->path + "' (" + kindOf(entry->type) + ")");
    }

    if (entry->type == '5')
    {
        size = 0;
    }

    if (size > quint64(std::numeric_limits<qint64>::max() / 2))
    {
        return Error(Error::Kind::Parse, "corrupt archive: absurd entry size");
    }

    entry->size = qint64(size);
    return std::nullopt;
}

// The kinds of entry a package can't have, in words.
const char* TarReader::kindOf(char type)
{
    switch (type)
    {
    case '1':
        return "hard link";
    case '2':
        return "symbolic link";
    case 'x':
    case 'g':
        return "pax extended header";
    case 'L':
    case 'K':
        return "GNU long-name extension";
    case '3':
    case '4':
        return "device node";
    case '6':
        return "FIFO";
    default:
        return "special";
    }
}

std::optional<Error> TarReader::endEntry()
{
    if (m_h.onEntryEnd && !m_h.onEntryEnd())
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
        qint64 taken = 0;

        if (const auto err = take(data + pos, size - pos, &taken))
        {
            return err;
        }

        pos += taken;
    }

    return std::nullopt;
}

std::optional<Error> TarReader::take(const char* data, qint64 size, qint64* taken)
{
    if (m_end)
    {
        *taken = size;

        return checkRest(data, size);
    }

    if (m_dataLeft > 0)
    {
        return takeData(data, size, taken);
    }

    if (m_padLeft > 0)
    {
        *taken = std::min(m_padLeft, size);

        m_padLeft -= *taken;
        return m_padLeft == 0 ? endEntry() : std::nullopt;
    }

    const qint64 need = TarFormat::kBlock - qint64(m_buf.size());
    *taken = std::min(need, size);

    m_buf.append(data, size_t(*taken));

    if (m_buf.size() != size_t(TarFormat::kBlock))
    {
        return std::nullopt;
    }

    const auto err = block(m_buf.data());

    m_buf.clear();

    if (err)
    {
        m_failure = err;
    }

    return err;
}

std::optional<Error> TarReader::takeData(const char* data, qint64 size, qint64* taken)
{
    *taken = std::min(m_dataLeft, size);

    if (m_h.onData && !m_h.onData(data, *taken))
    {
        return m_failure.value_or(Error(Error::Kind::Parse, "entry data refused"));
    }

    m_dataLeft -= *taken;
    return m_dataLeft == 0 && m_padLeft == 0 ? endEntry() : std::nullopt;
}

// Anything after the end marker must be zero padding (compressors/tar tools pad to 10 KiB).
std::optional<Error> TarReader::checkRest(const char* data, qint64 size)
{
    for (qint64 i = 0; i < size; ++i)
    {
        if (data[i])
        {
            return Error(Error::Kind::Parse, "unexpected data after the end of the archive");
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
