// +--------------------------------------------------------------------------------------------------+
// | File:        GrantNumbers.h                                                                      |
// | Description: The highest number of each package's grant that was seen: older ones count for      |
// |              nothing.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/Grant.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace updraft
{

// The highest number of each package's grant that was seen: older ones count for nothing.
class UPDRAFT_MODEL_EXPORT GrantNumbers
{
public:
    bool restore(std::string_view saved); // false (and nothing taken over) when the record is damaged
    std::string toJson() const;           // "" while none was seen
    // Whether this one may count; remembers it when it is newer. *news: it was.
    bool take(const Grant& g, bool* news);
    bool operator==(const GrantNumbers&) const = default;

private:
    std::map<std::string, std::int64_t> m_seen;
};

} // namespace updraft
