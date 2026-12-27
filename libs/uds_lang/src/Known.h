// +--------------------------------------------------------------------------------------------------+
// | File:        Known.h                                                                             |
// | Description: "*" is any one name.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::uds
{

// "*" is any one name. `whole`: everything below is the system's too.
struct Known
{
    const char* path;
    bool whole = false;
};

} // namespace updraft::uds
