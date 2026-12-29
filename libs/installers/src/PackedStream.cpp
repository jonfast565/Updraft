#include "PackedStream.h"

#include "updraft/base/Fs.h"

namespace updraft::installers
{

PackedStream::PackedStream(const std::string& file, Packing packing)
    : m_out(base::Fs::path(file), std::ios::binary | std::ios::trunc)
{
    constexpr int kLevel = 6; // 9 takes several times as long for about one percent
    if (packing != Packing::None)
    {
        m_gzip = std::make_unique<pkg::GzipCompressor>(packing == Packing::Stored ? 0 : kLevel);
    }
}

bool PackedStream::write(std::string_view bytes)
{
    m_out.write(bytes.data(), std::streamsize(bytes.size()));
    m_hash.add(bytes);
    m_size += std::int64_t(bytes.size());

    return bool(m_out);
}

bool PackedStream::put(std::string_view bytes)
{
    m_plain += std::int64_t(bytes.size());

    const auto sink = [this](std::string_view packed)
    {
        return write(packed);
    };

    return m_gzip ? m_gzip->write(bytes, sink) : write(bytes);
}

bool PackedStream::finish()
{
    const auto sink = [this](std::string_view packed)
    {
        return write(packed);
    };

    const bool ended = !m_gzip || m_gzip->finish(sink);

    m_out.close();
    return ended && bool(m_out);
}

} // namespace updraft::installers
