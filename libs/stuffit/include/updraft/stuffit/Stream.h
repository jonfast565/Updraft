// +--------------------------------------------------------------------------------------------------+
// | File:        Stream.h                                                                            |
// | Description: An open file, or a connection to a server.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Export.h"

#include <cstddef>
#include <cstdio>

namespace updraft::legacy
{

// An open file, or a connection to a server.
class UPDRAFT_STUFFIT_EXPORT Stream
{
public:
    virtual ~Stream() = default;
    virtual std::ptrdiff_t read(char* to,
                                std::size_t max) = 0; // bytes read, 0 at the end, -1 on an error or when nothing comes
    virtual bool write(const char* from, std::size_t count) = 0; // all of it

    enum class Ready
    {
        Yes, // read() comes back at once, with bytes or with the end
        No,
        Unknown // this one can't tell
    };

    virtual Ready ready() { return Ready::Unknown; }

    virtual bool finish() = 0; // close; true when all that was written is on the disk
};

} // namespace updraft::legacy
