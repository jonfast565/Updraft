// +--------------------------------------------------------------------------------------------------+
// | File:        SelfServiceReader.h                                                                 |
// | Description: Only to look at: what is damaged is left out.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

// Only to look at: what is damaged is left out.
class SelfServiceReader
{
public:
    static void write(const State& s, base::Json* o);

    static void read(const base::Json& o, State* s);
};

} // namespace updraft::legacy
