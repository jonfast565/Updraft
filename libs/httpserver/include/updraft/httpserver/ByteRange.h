// +--------------------------------------------------------------------------------------------------+
// | File:        ByteRange.h                                                                         |
// | Description: A single byte range from a Range header ("bytes=a-" or "bytes=a-b") over a body of  |
// |              `size` bytes.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"

#include <cstdint>
#include <string_view>

namespace updraft::http
{

// A single byte range from a Range header ("bytes=a-" or "bytes=a-b") over a body of `size` bytes. Anything else
// (several ranges, suffix ranges, junk) is ignored and the whole body is sent; a start at or past the end is
// unsatisfiable.
struct UPDRAFT_HTTPSERVER_EXPORT ByteRange
{
    std::uint64_t first = 0;
    std::uint64_t length = 0;
    enum class Kind
    {
        Whole,
        Part,
        Unsatisfiable
    };
    static Kind parse(std::string_view header, std::uint64_t size, ByteRange* out);
};

} // namespace updraft::http
