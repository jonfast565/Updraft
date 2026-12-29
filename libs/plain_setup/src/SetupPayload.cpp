#include "updraft/plain_setup/SetupPayload.h"

#include "updraft/base/Sha256.h"
#include "updraft/package/GzipDecompressor.h"

#include <algorithm>

namespace updraft::plain_setup
{

namespace
{

constexpr std::size_t kBlock = 64 * 1024;
constexpr const char* kDamaged = "This file is damaged. Download it again.";

}

std::string SetupPayload::tail(std::int64_t list, std::int64_t contents, std::string_view hash)
{
    std::string out;

    for (const std::int64_t number : { list, contents })
    {
        for (int i = 0; i < 8; ++i)
        {
            out += char(number >> (8 * i) & 0xff);
        }
    }

    return out + std::string(hash) + std::string(kMark);
}

std::int64_t SetupPayload::number(std::string_view bytes)
{
    std::int64_t out = 0;

    for (std::size_t i = bytes.size(); i-- > 0;)
    {
        out = out << 8 | static_cast<unsigned char>(bytes[i]);
    }

    return out;
}

// The directory of a program names the place of its signature: the fifth of its tables.
std::int64_t SetupPayload::endOf(SetupSource& source)
{
    const std::int64_t all = source.size();
    const auto start = source.read(0, 64);

    if (!start || !start->starts_with("MZ"))
    {
        return all;
    }

    const std::int64_t header = number(std::string_view(*start).substr(60, 4));
    const auto program = header < all - 256 ? source.read(header, 256) : std::nullopt;

    if (!program || !program->starts_with(std::string_view("PE\0\0", 4)))
    {
        return all;
    }

    constexpr std::size_t kOptional = 24;
    const bool is64 = number(std::string_view(*program).substr(kOptional, 2)) == 0x20b;
    const std::size_t entry = kOptional + (is64 ? 112 : 96) + 4 * 8;
    const std::int64_t at = number(std::string_view(*program).substr(entry, 4));
    const std::int64_t size = number(std::string_view(*program).substr(entry + 4, 4));

    return at > 0 && size > 0 && at + size == all ? at : all;
}

std::optional<SetupPayload> SetupPayload::find(SetupSource& source, std::string* why)
{
    constexpr std::int64_t kPadding = 7; // before a signature
    const std::int64_t end = endOf(source);

    why->clear();

    for (std::int64_t pad = 0; pad <= kPadding && end - pad >= std::int64_t(kTail); ++pad)
    {
        const std::int64_t at = end - pad - std::int64_t(kTail);
        const auto tail = source.read(at, kTail);

        if (!tail || !tail->ends_with(kMark))
        {
            continue;
        }

        SetupPayload out;
        out.m_listSize = number(std::string_view(*tail).substr(0, 8));
        out.m_contents = number(std::string_view(*tail).substr(8, 8));
        out.m_hash = tail->substr(16, 32);
        *why = kDamaged;

        if (out.m_listSize <= 0 || out.m_listSize > std::int64_t(SetupList::kLongest) || out.m_contents < 0 ||
            out.m_contents > at - out.m_listSize)
        {
            return std::nullopt;
        }

        out.m_start = at - out.size();

        const auto text = source.read(out.m_start, std::size_t(out.m_listSize));
        auto list = text ? SetupList::read(*text, why) : std::nullopt;

        if (!list)
        {
            return std::nullopt;
        }

        why->clear();
        out.m_list = std::move(*list);
        return out;
    }

    return std::nullopt;
}

std::string SetupPayload::check(SetupSource& source, const Progress& progress) const
{
    base::Sha256 hash;

    for (std::int64_t done = 0; done < size();)
    {
        const auto count = std::size_t(std::min<std::int64_t>(kBlock, size() - done));
        const auto part = source.read(m_start + done, count);

        if (!part)
        {
            return kDamaged;
        }

        hash.add(*part);
        done += std::int64_t(count);

        if (!progress(done, size()))
        {
            return "cancelled";
        }
    }

    return hash.finish() == m_hash ? "" : kDamaged;
}

std::string SetupPayload::unpack(SetupSource& source, const Sink& sink) const
{
    pkg::GzipDecompressor gzip;
    std::string why;

    const auto take = [&](std::string_view part)
    {
        why = sink(part);
        return why.empty();
    };

    for (std::int64_t done = 0; done < m_contents;)
    {
        const auto count = std::size_t(std::min<std::int64_t>(kBlock, m_contents - done));

        const auto part = source.read(m_start + m_listSize + done, count);
        if (!part || gzip.feed(*part, take))
        {
            return why.empty() ? kDamaged : why;
        }

        done += std::int64_t(count);
    }

    return gzip.finished() ? "" : kDamaged;
}

} // namespace updraft::plain_setup
