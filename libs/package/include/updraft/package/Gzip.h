#pragma once
#include "updraft/package/Export.h"
#include "updraft/base/Result.h"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace updraft::pkg {

// Streaming gzip, as Zstd.h: for packages that old systems open, whose own tools know it too (WinZip, StuffIt Expander).
class UPDRAFT_PACKAGE_EXPORT GzipCompressor {
public:
    using Sink = std::function<bool(std::string_view)>;   // return false to abort

    explicit GzipCompressor(int level = 9);               // the same input gives the same bytes: no date, name or system in it
    ~GzipCompressor();
    GzipCompressor(const GzipCompressor &) = delete;
    GzipCompressor &operator=(const GzipCompressor &) = delete;
    bool write(std::string_view data, const Sink &sink);
    bool finish(const Sink &sink);

private:
    struct Impl;
    bool step(std::string_view data, bool end, const Sink &sink);
    std::unique_ptr<Impl> d;
    bool m_failed = false;
};

class UPDRAFT_PACKAGE_EXPORT GzipDecompressor {
public:
    GzipDecompressor();
    ~GzipDecompressor();
    GzipDecompressor(const GzipDecompressor &) = delete;
    GzipDecompressor &operator=(const GzipDecompressor &) = delete;
    // As ZstdDecompressor. Its checksum is part of it: a stream that is finished arrived whole.
    std::optional<base::Error> feed(std::string_view data, const std::function<bool(std::string_view)> &sink);
    bool finished() const { return m_done; }

    static bool is(std::string_view head) { return head.size() >= 2 && head[0] == '\x1f' && head[1] == '\x8b'; }

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool m_done = false;
};

} // namespace updraft::pkg
