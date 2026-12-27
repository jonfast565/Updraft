// +--------------------------------------------------------------------------------------------------+
// | File:        DownloadRecord.h                                                                    |
// | Description: A download as the state database keeps it, with its progress, expected hash,        |
// |              attempts and last error.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/state/Export.h"

#include <cstdint>
#include <string>

namespace updraft
{

struct UPDRAFT_STATE_EXPORT DownloadRecord
{
    int id = 0;
    std::string url;
    std::string dest; // UTF-8 path
    std::int64_t size = -1;
    std::int64_t received = 0;
    std::string sha256;
    std::string state; // queued | active | paused | done | failed
    int attempts = 0;
    std::string lastError;
};

} // namespace updraft
