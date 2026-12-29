#include "updraft/package/TarWriter.h"

#include "TarFormat.h"
#include "updraft/package/TarEntry.h"

#include <algorithm>
#include <cstring>

namespace updraft::pkg
{

using quint64 = std::uint64_t;
using qint64 = std::int64_t;

// Digits by hand: the C libraries of old systems don't know %llo.
void TarWriter::putDigits(char* to, int digits, quint64 v)
{
    for (int i = digits - 1; i >= 0; --i, v >>= 3)
    {
        to[i] = char('0' + (v & 7));
    }
}

void TarWriter::putOctal(char* field, int width, quint64 v)
{
    putDigits(field, width - 1, v);
    field[width - 1] = '\0';
}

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

        const std::string pre = full.substr(0, i);
        const std::string nm = full.substr(i + 1);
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

void TarWriter::fillHeader(char* h, const TarEntry& e, qint64 size, const std::string& name, const std::string& prefix)
{
    memset(h, 0, TarFormat::kBlock);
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
    putDigits(h + 148, 6, TarFormat::sumHeader(h));
    h[154] = '\0';
    h[155] = ' ';
}

bool TarWriter::addEntry(const TarEntry& e, std::string* err)
{
    const bool streamed = e.size >= 0 && e.data.empty();
    const qint64 size = e.type == '0' ? (streamed ? e.size : qint64(e.data.size())) : 0;
    std::string name;
    std::string prefix;
    std::string path = e.path;

    if (e.type == '5' && (path.empty() || path.back() != '/'))
    {
        path += '/';
    }

    if (!encodeName(path, &name, &prefix, err))
    {
        return false;
    }

    if (e.linkName.size() > 100)
    {
        if (err)
        {
            *err = "a link leads too far for the package format (max 100 bytes): " + e.path;
        }

        return false;
    }

    char h[TarFormat::kBlock];

    fillHeader(h, e, size, name, prefix);

    const auto failed = [err]
    {
        if (err)
        {
            *err = "write failed";
        }

        return false;
    };

    if (!put(h, TarFormat::kBlock))
    {
        return failed();
    }

    if (streamed)
    {
        m_remaining = size;
        m_total = size;
        return true;
    }

    if (size <= 0)
    {
        return true;
    }

    if (!put(e.data.data(), size))
    {
        return failed();
    }

    const int pad = int((TarFormat::kBlock - size % TarFormat::kBlock) % TarFormat::kBlock);
    static const char zeros[TarFormat::kBlock] = { 0 };

    return pad == 0 || put(zeros, pad) || failed();
}

bool TarWriter::beginFile(const std::string& path, qint64 size, int mode, std::string* err)
{
    TarEntry entry;
    entry.path = path;
    entry.mode = mode;
    entry.size = size;

    if (size == 0)
    {
        entry.size = -1;
        return addEntry(entry, err);
    }

    return addEntry(entry, err);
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

    const int pad = int((TarFormat::kBlock - m_total % TarFormat::kBlock) % TarFormat::kBlock);
    static const char zeros[TarFormat::kBlock] = { 0 };

    m_total = 0;
    return pad == 0 || put(zeros, pad);
}

bool TarWriter::finish()
{
    static const char zeros[TarFormat::kBlock * 2] = { 0 };

    return put(zeros, sizeof zeros);
}

} // namespace updraft::pkg
