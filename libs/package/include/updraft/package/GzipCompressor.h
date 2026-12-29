// +--------------------------------------------------------------------------------------------------+
// | File:        GzipCompressor.h                                                                    |
// | Description: Streaming gzip, as Zstd.h: for packages that old systems open, whose own tools know |
// |              it too (WinZip, StuffIt Expander).                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <functional>
#include <memory>
#include <string_view>

namespace updraft::pkg
{

// Streaming gzip, as Zstd.h: for packages that old systems open, whose own tools know it too (WinZip, StuffIt
// Expander).
class UPDRAFT_PACKAGE_EXPORT GzipCompressor
{
public:
    using Sink = std::function<bool(std::string_view)>; // return false to abort

    // The same input gives the same bytes: no date, name or system in it. Level 0 only wraps them.
    explicit GzipCompressor(int level = 9);
    ~GzipCompressor();
    GzipCompressor(const GzipCompressor&) = delete;
    GzipCompressor& operator=(const GzipCompressor&) = delete;
    bool write(std::string_view data, const Sink& sink);
    bool finish(const Sink& sink);

private:
    struct Impl;
    bool step(std::string_view data, bool end, const Sink& sink);
    std::unique_ptr<Impl> d;
    bool m_failed = false;
};

} // namespace updraft::pkg
