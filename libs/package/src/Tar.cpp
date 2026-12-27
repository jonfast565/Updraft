#include "updraft/package/Tar.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace updraft::pkg
{

using base::Error;
using quint64 = std::uint64_t;
using qint64 = std::int64_t;

namespace
{

constexpr int kBlock = 512;

// Digits by hand: the C libraries of old systems don't know %llo.
void putDigits(char* to, int digits, quint64 v)
{
    for (int i = digits - 1; i >= 0; --i, v >>= 3)
    {
        to[i] = char('0' + (v & 7));
    }
}

void putOctal(char* field, int width, quint64 v)
{
    putDigits(field, width - 1, v);
    field[width - 1] = '\0';
}

quint64 sumHeader(const char* h)
{
    quint64 s = 0;

    for (int i = 0; i < kBlock; ++i)
    {
        s += (i >= 148 && i < 156) ? ' ' : static_cast<unsigned char>(h[i]);
    }

    return s;
}

bool allZero(const char* b)
{
    for (int i = 0; i < kBlock; ++i)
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
bool parseOctal(const char* p, int n, quint64* out)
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

std::string field(const char* p, int n)
{
    int len = 0;

    while (len < n && p[len])
    {
        ++len;
    }

    return std::string(p, size_t(len));
}

} // namespace

bool TarWriter::encodeName(const std::string& full, std::string* name, std::string* prefix, std::string* err)
{
    if (full.size() <= 100)
    {
        *name = full;
        prefix->clear();
        return true;
    }

    for (size_t i = full.size() - 1; i > 0; --i)
    {
        if (full[i] != '/')
        {
            continue;
        }

        const std::string pre = full.substr(0, i), nm = full.substr(i + 1);
        if (pre.size() <= 155 && nm.size() <= 100 && !nm.empty())
        {
            *name = nm;
            *prefix = pre;
            return true;
        }
    }

    if (err)
    {
        *err = "path too long for the package format (max 100 bytes for the name, 155 for the directory): " + full;
    }

    return false;
}

bool TarWriter::addEntry(const TarEntry& e, std::string* err)
{
    const bool streamed = e.size >= 0 && e.data.empty();
    const qint64 size = e.type == '0' ? (streamed ? e.size : qint64(e.data.size())) : 0;
    char h[kBlock];
    memset(h, 0, sizeof h);
    std::string name, prefix;
    std::string path = e.path;

    if (e.type == '5' && (path.empty() || path.back() != '/'))
    {
        path += '/';
    }

    if (!encodeName(path, &name, &prefix, err))
    {
        return false;
    }

    memcpy(h, name.data(), name.size());
    putOctal(h + 100, 8, quint64(e.mode & 07777));
    putOctal(h + 108, 8, 0);
    putOctal(h + 116, 8, 0);
    putOctal(h + 124, 12, quint64(size));
    putOctal(h + 136, 12, 0); // fixed mtime: deterministic output
    h[156] = e.type;
    memcpy(h + 157, e.linkName.data(), std::min<size_t>(e.linkName.size(), 100));
    memcpy(h + 257, "ustar", 5); // magic "ustar\0"
    h[262] = '\0';
    h[263] = '0';
    h[264] = '0';
    memcpy(h + 345, prefix.data(), prefix.size());
    putDigits(h + 148, 6, sumHeader(h));
    h[154] = '\0';
    h[155] = ' ';

    if (!put(h, kBlock))
    {
        if (err)
        {
            *err = "write failed";
        }

        return false;
    }

    if (streamed)
    {
        m_remaining = size;
        m_total = size;
        return true;
    }

    if (size > 0)
    {
        if (!put(e.data.data(), size))
        {
            if (err)
            {
                *err = "write failed";
            }

            return false;
        }

        const int pad = int((kBlock - size % kBlock) % kBlock);
        static const char zeros[kBlock] = { 0 };
        if (pad && !put(zeros, pad))
        {
            if (err)
            {
                *err = "write failed";
            }

            return false;
        }
    }

    return true;
}

bool TarWriter::beginFile(const std::string& path, qint64 size, int mode, std::string* err)
{
    TarEntry e;
    e.path = path;
    e.mode = mode;
    e.size = size;

    if (size == 0)
    {
        e.size = -1;
        return addEntry(e, err);
    }

    return addEntry(e, err);
}

bool TarWriter::writeData(const char* data, qint64 size)
{
    if (size > m_remaining)
    {
        return false;
    }

    m_remaining -= size;
    return put(data, size);
}

bool TarWriter::endFile()
{
    if (m_remaining != 0)
    {
        return false;
    }

    const int pad = int((kBlock - m_total % kBlock) % kBlock);
    static const char zeros[kBlock] = { 0 };
    m_total = 0;
    return pad == 0 || put(zeros, pad);
}

bool TarWriter::finish()
{
    static const char zeros[kBlock * 2] = { 0 };
    return put(zeros, sizeof zeros);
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
    if (!parseOctal(b + 148, 8, &stored) || stored != sumHeader(b))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad header checksum");
    }

    if (memcmp(b + 257, "ustar", 5) != 0)
    {
        return Error(Error::Kind::Parse, "unsupported archive format (not POSIX ustar)");
    }

    TarEntry e;
    e.type = b[156] == '\0' ? '0' : b[156];
    const std::string name = field(b, 100), prefix = field(b + 345, 155);
    e.path = prefix.empty() ? name : prefix + '/' + name;

    if (!e.path.empty() && e.path.back() == '/')
    {
        e.path.pop_back();
    }

    quint64 mode = 0, size = 0;

    if (!parseOctal(b + 100, 8, &mode))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad mode field");
    }

    if (!parseOctal(b + 124, 12, &size))
    {
        return Error(Error::Kind::Parse, "corrupt archive: bad size field (large-file extensions are not supported)");
    }

    e.mode = int(mode & 07777);
    e.linkName = field(b + 157, 100);

    if (e.type != '0' && e.type != '5')
    {
        const char t = e.type;
        const char* kind = t == '1'                 ? "hard link"
                           : t == '2'               ? "symbolic link"
                           : (t == 'x' || t == 'g') ? "pax extended header"
                           : (t == 'L' || t == 'K') ? "GNU long-name extension"
                           : (t == '3' || t == '4') ? "device node"
                           : t == '6'               ? "FIFO"
                                                    : "special";
        return Error(Error::Kind::Parse, "unsupported archive entry '" + e.path + "' (" + kind + ")");
    }

    if (e.type == '5')
    {
        size = 0;
    }

    if (size > quint64(std::numeric_limits<qint64>::max() / 2))
    {
        return Error(Error::Kind::Parse, "corrupt archive: absurd entry size");
    }

    e.size = qint64(size);

    if (m_h.onEntry && !m_h.onEntry(e))
    {
        return m_failure.value_or(Error(Error::Kind::Parse, "entry refused"));
    }

    m_dataLeft = e.size;
    m_padLeft = e.size ? (kBlock - e.size % kBlock) % kBlock : 0;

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

        const qint64 need = kBlock - qint64(m_buf.size());
        const qint64 n = std::min(need, size - pos);
        m_buf.append(data + pos, size_t(n));
        pos += n;

        if (m_buf.size() == size_t(kBlock))
        {
            const auto err = block(m_buf.data());
            m_buf.clear();

            if (err)
            {
                m_failure = err;
                return err;
            }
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
