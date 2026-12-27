// +--------------------------------------------------------------------------------------------------+
// | File:        ZstdCompressor.h                                                                    |
// | Description: Streaming zstd.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::pkg
{

// Streaming zstd. Both directions work on chunks so multi-GB payloads never sit in memory.
class UPDRAFT_PACKAGE_EXPORT ZstdCompressor
{
public:
    using Sink = std::function<bool(std::string_view)>; // return false to abort

    explicit ZstdCompressor(int level = 9);
    ~ZstdCompressor();
    ZstdCompressor(const ZstdCompressor&) = delete;
    ZstdCompressor& operator=(const ZstdCompressor&) = delete;
    bool write(std::string_view data, const Sink& sink);
    bool finish(const Sink& sink);

    bool failed() const { return m_failed; }

    // Convenience for tests and small buffers.
    static std::string compress(std::string_view in, int level = 3);

private:
    struct Impl;
    bool step(std::string_view data, bool end, const Sink& sink);
    std::unique_ptr<Impl> d;
    bool m_failed = false;
};

} // namespace updraft::pkg
