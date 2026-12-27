// +--------------------------------------------------------------------------------------------------+
// | File:        PlainText.h                                                                         |
// | Description: Text from a machine made safe to print: escape sequences and control characters     |
// |              taken out, line ends made plain.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::results
{

// Text from a machine made safe to print: escape sequences and control characters taken out, line ends made plain. A
// lone carriage return, which can hide what was printed before it, becomes a new line.
class UPDRAFT_RESULTS_EXPORT PlainText
{
public:
    static std::string clean(std::string_view s);

private:
    static std::size_t pastEscape(std::string_view s, std::size_t i, char kind);
};

} // namespace updraft::results
