// +--------------------------------------------------------------------------------------------------+
// | File:        Utf16Less.h                                                                         |
// | Description: Order of a QMap keyed by text: UTF-16 code units.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

#include <cstring>

namespace updraft::uds
{

// Order of a QMap keyed by text: UTF-16 code units.
struct Utf16Less
{
    bool operator()(const std::string& a, const std::string& b) const
    {
        return base::Text::toUtf16(a) < base::Text::toUtf16(b);
    }
};

} // namespace updraft::uds
