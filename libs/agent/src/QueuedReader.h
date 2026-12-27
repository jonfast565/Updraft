// +--------------------------------------------------------------------------------------------------+
// | File:        QueuedReader.h                                                                      |
// | Description: One saved entry, checked as strictly as the signed command it came from was.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/QueuedFetch.h"
#include "updraft/base/Json.h"

#include <algorithm>

namespace updraft::agent
{

// One saved entry, checked as strictly as the signed command it came from was.
class QueuedReader
{
public:
    static std::optional<QueuedFetch> read(const base::Json& o);

private:
    static bool hexHash(std::string_view s)
    {
        const auto matches = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return s.size() == 64 && std::ranges::all_of(s, matches);
    }
};

} // namespace updraft::agent
