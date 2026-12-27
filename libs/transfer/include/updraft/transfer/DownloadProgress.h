// +--------------------------------------------------------------------------------------------------+
// | File:        DownloadProgress.h                                                                  |
// | Description: How far a download is: bytes received and expected, speed and attempt.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/transfer/Export.h"

#include <cstdint>

namespace updraft
{

struct UPDRAFT_TRANSFER_EXPORT DownloadProgress
{
    int id = 0;
    std::int64_t received = 0;
    std::int64_t total = -1;
    double bytesPerSec = 0;
    int attempt = 0;
};

} // namespace updraft
