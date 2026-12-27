// +--------------------------------------------------------------------------------------------------+
// | File:        Http206.h                                                                           |
// | Description: Tables and small parsers the manager needs; static members of one class, as         |
// |              everywhere here.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/transfer/DownloadManager.h"

#include <optional>

namespace updraft
{

// Tables and small parsers the manager needs; static members of one class, as everywhere here.
class Http206
{
public:
    static const char* stateName(DownloadManager::State s);

    static bool isRetryableStatus(int s) { return s == 408 || s == 429 || (s >= 500 && s <= 599); }

    static bool hasHeader(const io::HttpResponse& r, std::string_view name);

    // The first "bytes <first>-<last>/<length|*>" in a Content-Range value (white space after "bytes" required).
    struct Range
    {
        std::int64_t first = 0;
        std::int64_t length = -1;
    }; // length -1 = '*'

    static std::optional<Range> contentRange(std::string_view v);

private:
    static bool digits(std::string_view& s, std::string* out);

    static std::optional<Range> rangeAt(std::string_view s);
};

} // namespace updraft
