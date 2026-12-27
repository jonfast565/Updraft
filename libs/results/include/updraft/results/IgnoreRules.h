// +--------------------------------------------------------------------------------------------------+
// | File:        IgnoreRules.h                                                                       |
// | Description: What may differ between two outputs that still count as the same.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"
#include "updraft/results/Row.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::results
{

// What may differ between two outputs that still count as the same.
struct UPDRAFT_RESULTS_EXPORT IgnoreRules
{
    bool blanks = false;             // white space at the end of lines, and empty lines at the end
    bool names = false;              // the machine's name (whole, and up to its first dot) and its id
    std::vector<std::string> values; // "serial=*": the text up to the star, and whatever follows it to the next space

    bool any() const { return blanks || names || !values.empty(); }

    std::string text() const; // "Ignoring trailing blanks and machine names", "" when nothing is ignored
    static std::vector<std::string> parse(std::string_view list); // "serial=*, pid *": items by comma
    // One line as it is compared.
    std::string apply(std::string_view line, const Row& row) const;

    static void replaceWord(std::string* s, const std::string& what);
    static void replaceAfter(std::string* s, const std::string& prefix);
};

} // namespace updraft::results
