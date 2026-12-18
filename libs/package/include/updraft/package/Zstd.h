#pragma once
#include "updraft/package/Export.h"
#include "updraft/base/Result.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::pkg {

// Streaming zstd. Both directions work on chunks so multi-GB payloads never sit in memory.
class UPDRAFT_PACKAGE_EXPORT ZstdCompressor {
public:
    using Sink = std::function<bool(std::string_view)>;   // return false to abort

    explicit ZstdCompressor(int level = 9);
    ~ZstdCompressor();
    ZstdCompressor(const ZstdCompressor &) = delete;
    ZstdCompressor &operator=(const ZstdCompressor &) = delete;
    bool write(std::string_view data, const Sink &sink);
    bool finish(const Sink &sink);
    bool failed() const { return m_failed; }

    // Convenience for tests and small buffers.
    static std::string compress(std::string_view in, int level = 3);

private:
    struct Impl;
    bool step(std::string_view data, bool end, const Sink &sink);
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
    std::optional<base::Error> feed(std::string_view data, const std::function<bool(std::string_view)> &sink);
    bool finished() const { return m_frameDone; }       // a complete frame has been decoded
    bool midFrame() const { return m_midFrame; }         // input ended inside a frame -> truncated
private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool m_frameDone = false;
    bool m_midFrame = false;
};

} // namespace updraft::pkg
