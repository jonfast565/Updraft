#pragma once
#include "updraft/package/Export.h"
#include "updraft/core/Result.h"

#include <QByteArray>
#include <functional>
#include <memory>

namespace updraft::pkg {

// Streaming zstd. Both directions work on chunks so multi-GB payloads never sit in memory.
class UPDRAFT_PACKAGE_EXPORT ZstdCompressor {
public:
    explicit ZstdCompressor(int level = 9);
    ~ZstdCompressor();
    ZstdCompressor(const ZstdCompressor &) = delete;
    ZstdCompressor &operator=(const ZstdCompressor &) = delete;
    // Compressed bytes are passed to `sink` (return false to abort).
    bool write(const char *data, qint64 size, const std::function<bool(const QByteArray &)> &sink);
    bool finish(const std::function<bool(const QByteArray &)> &sink);
    bool failed() const { return m_failed; }
private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool m_failed = false;
};

class UPDRAFT_PACKAGE_EXPORT ZstdDecompressor {
public:
    ZstdDecompressor();
    ~ZstdDecompressor();
    ZstdDecompressor(const ZstdDecompressor &) = delete;
    ZstdDecompressor &operator=(const ZstdDecompressor &) = delete;
    // Feeds compressed input; decompressed chunks go to `sink` (return false to abort, e.g. a size limit).
    // Returns an error for corrupt input. After a complete frame, `finished()` is true.
    std::optional<Error> feed(const char *data, qint64 size, const std::function<bool(const char *, qint64)> &sink);
    bool finished() const { return m_frameDone; }       // a complete frame has been decoded
    bool midFrame() const { return m_midFrame; }         // input ended inside a frame -> truncated
private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool m_frameDone = false;
    bool m_midFrame = false;
};

// Convenience for tests and small buffers.
UPDRAFT_PACKAGE_EXPORT QByteArray zstdCompress(const QByteArray &in, int level = 3);

} // namespace updraft::pkg
