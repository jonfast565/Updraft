// +--------------------------------------------------------------------------------------------------+
// | File:        Builder.h                                                                           |
// | Description: Streams tar entries through zstd into `out`.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Item.h"
#include "updraft/base/Error.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/GzipCompressor.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarWriter.h"
#include "updraft/package/ZstdCompressor.h"

#include <cstddef>
#include <cstdio>
#include <optional>

namespace updraft::pkg
{

// Streams tar entries through zstd into `out`.
class Builder
{
public:
    static constexpr std::size_t kChunk = 256 * 1024;

    static base::Error ioErr(std::string m) { return base::Error(base::Error::Kind::Io, std::move(m)); }

public:
    Builder(std::FILE* out, const BuildOptions& o)
        : m_progress(o.progress),
          m_z(o.compressionLevel),
          m_gz(o.compressionLevel),
          m_gzip(o.compression == BuildOptions::Compression::Gzip),
          m_tar(
              [this](const char* d, std::int64_t n)
              {
                  const std::string_view part(d, size_t(n));

                  return m_gzip ? m_gz.write(part, m_sink) : m_z.write(part, m_sink);
              })
    {
        m_sink = [this, out](std::string_view b)
        {
            return m_ok = m_ok && std::fwrite(b.data(), 1, b.size(), out) == b.size();
        };
    }

    std::optional<base::Error> blob(const std::string& name, std::string_view data);

    std::optional<base::Error> dir(const std::string& name)
    {
        TarEntry entry;
        entry.path = name;
        entry.type = '5';
        entry.mode = 0755;

        return add(entry);
    }

    std::optional<base::Error> file(const std::string& name, const Item& it);

    void expect(std::int64_t bytes) { m_total = bytes; }

    bool finish() { return m_tar.finish() && (m_gzip ? m_gz.finish(m_sink) : m_z.finish(m_sink)) && m_ok; }

private:
    std::optional<base::Error> add(const TarEntry& e);

    bool went(std::int64_t bytes)
    {
        m_done += bytes;
        return !m_progress || m_progress(m_done, m_total);
    }

    std::function<bool(std::int64_t, std::int64_t)> m_progress;
    std::int64_t m_done = 0;
    std::int64_t m_total = 0;
    ZstdCompressor m_z;
    GzipCompressor m_gz;
    bool m_gzip;
    ZstdCompressor::Sink m_sink;
    TarWriter m_tar;
    bool m_ok = true;
    std::string m_buf = std::string(kChunk, '\0');
};

} // namespace updraft::pkg
