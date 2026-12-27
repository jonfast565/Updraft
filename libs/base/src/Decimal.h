// +--------------------------------------------------------------------------------------------------+
// | File:        Decimal.h                                                                           |
// | Description: Doubles as text.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace updraft::base
{

// Doubles as text. The C++ library of Mac OS X before 13.3 (writing) and 26 (reading) has no such functions: the client
// for old Macs is built with UPDRAFT_OLD_CHARCONV and uses C's, in the "C" locale it never leaves.
class Decimal
{
public:
    static bool read(const char* from, const char* to, double* d);

    // The shortest text that reads back as the same double.
    static char* write(double d, char* from, char* to);
};

} // namespace updraft::base
