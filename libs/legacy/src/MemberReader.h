// +--------------------------------------------------------------------------------------------------+
// | File:        MemberReader.h                                                                      |
// | Description: A damaged one is none: the computer joins again, and its updates go on.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

// A damaged one is none: the computer joins again, and its updates go on.
class MemberReader
{
public:
    static base::Json write(const State::Member& m);

    static State::Member read(const base::Json& o);
};

} // namespace updraft::legacy
