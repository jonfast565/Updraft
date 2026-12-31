// +--------------------------------------------------------------------------------------------------+
// | File:        TrustText.h                                                                         |
// | Description: A trust file as text: who may do what, and until when.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/TrustFile.h"

#include <ostream>

// A trust file as text: who may do what, and until when.
class TrustText
{
public:
    static void print(const updraft::TrustFile& f, std::ostream& out);
};
