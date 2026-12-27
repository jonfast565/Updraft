// +--------------------------------------------------------------------------------------------------+
// | File:        CaseException.h                                                                     |
// | Description: A character whose other case in Qt differs from what utf8proc gives, with the       |
// |              characters Qt gave.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <utf8proc.h>
#include <cstdlib>

namespace updraft::base
{

struct CaseException
{
    char32_t c;
    char32_t to[3];
};

} // namespace updraft::base
