// +--------------------------------------------------------------------------------------------------+
// | File:        OpTable.h                                                                           |
// | Description: The table of the script language's operations, and the names the compiler handles   |
// |              itself as control flow.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpSpec.h"
#include "updraft/uds_lang/Export.h"

#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

class UPDRAFT_UDS_LANG_EXPORT OpTable
{
public:
    static const OpSpec* find(std::string_view name); // ASCII case-insensitive
    static const std::vector<OpSpec>& all();
    static bool isControl(std::string_view lowerName); // handled by the compiler itself (Goto, Call, ...)
    static std::vector<std::string> controlKeywords(); // the same set, lower case, sorted (editor grammars)

private:
    static std::vector<OpSpec> build();
    static std::string lower(std::string_view s);
    static const std::set<std::string, std::less<>>& controls();
};

} // namespace updraft::uds
