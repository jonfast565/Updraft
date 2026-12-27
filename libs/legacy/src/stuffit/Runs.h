// +--------------------------------------------------------------------------------------------------+
// | File:        Runs.h                                                                              |
// | Description: Four equal bytes are followed by how many more of them there were.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"

#include <new>

namespace updraft::legacy::stuffit
{

// Four equal bytes are followed by how many more of them there were.
class Runs
{
public:
    void put(unsigned char c, ForkWriter& out);

private:
    unsigned char m_last = 0;
    int m_same = 0;
};

} // namespace updraft::legacy::stuffit
