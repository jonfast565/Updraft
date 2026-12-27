// +--------------------------------------------------------------------------------------------------+
// | File:        GzipDecompressor.h                                                                  |
// | Description: Unpacks gzip data piece by piece as it arrives.                                     |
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

class UPDRAFT_PACKAGE_EXPORT GzipDecompressor
{
public:
    GzipDecompressor();
    ~GzipDecompressor();
    GzipDecompressor(const GzipDecompressor&) = delete;
    GzipDecompressor& operator=(const GzipDecompressor&) = delete;
    // As ZstdDecompressor. Its checksum is part of it: a stream that is finished arrived whole.
    std::optional<base::Error> feed(std::string_view data, const std::function<bool(std::string_view)>& sink);

    bool finished() const { return m_done; }

    static bool is(std::string_view head) { return head.size() >= 2 && head[0] == '\x1f' && head[1] == '\x8b'; }

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool m_done = false;
};

} // namespace updraft::pkg
