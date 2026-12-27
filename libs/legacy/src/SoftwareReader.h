// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareReader.h                                                                    |
// | Description: Writes and reads the software part of an old client's state, refusing damage that   |
// |              could let old grants back in.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

class SoftwareReader
{
public:
    static void write(const State& s, base::Json* o);

    // What was accepted has to be right: starting empty would let an old catalogue or a withdrawn grant back in. The
    // rest can be found out again.
    static bool read(const base::Json& o, State* s);
};

} // namespace updraft::legacy
