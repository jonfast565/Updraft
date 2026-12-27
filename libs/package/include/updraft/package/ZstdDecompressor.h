// +--------------------------------------------------------------------------------------------------+
// | File:        ZstdDecompressor.h                                                                  |
// | Description: Unpacks zstd data piece by piece, telling a finished frame from a truncated one.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/package/Export.h"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace updraft::pkg
{

class UPDRAFT_PACKAGE_EXPORT ZstdDecompressor
{
public:
    ZstdDecompressor();
    ~ZstdDecompressor();
    ZstdDecompressor(const ZstdDecompressor&) = delete;
    ZstdDecompressor& operator=(const ZstdDecompressor&) = delete;
    // Feeds compressed input; decompressed chunks go to `sink` (return false to abort, e.g. a size limit).
    // Returns an error for corrupt input. After a complete frame, `finished()` is true.
    std::optional<base::Error> feed(std::string_view data, const std::function<bool(std::string_view)>& sink);

    bool finished() const { return m_frameDone; } // a complete frame has been decoded

    bool midFrame() const { return m_midFrame; } // input ended inside a frame -> truncated
private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool m_frameDone = false;
    bool m_midFrame = false;
};

} // namespace updraft::pkg
