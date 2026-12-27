// +--------------------------------------------------------------------------------------------------+
// | File:        Query.h                                                                             |
// | Description: The query of a request target ("a=1&b=x%20y").                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::http
{

// The query of a request target ("a=1&b=x%20y"). Names and values are percent-decoded; '+' is kept as '+'.
class UPDRAFT_HTTPSERVER_EXPORT Query
{
public:
    static Query parse(std::string_view raw);
    std::string value(std::string_view name) const; // the first item with that name, "" when absent
    bool has(std::string_view name) const;

    const std::string& raw() const
    {
        return m_raw;
    } // as it was sent, for what is read more strictly (base::FormFields)

private:
    std::string m_raw;
    std::vector<std::pair<std::string, std::string>> m_items;
};

} // namespace updraft::http
