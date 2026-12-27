// +--------------------------------------------------------------------------------------------------+
// | File:        DownloadRequest.h                                                                   |
// | Description: What to download and where to, with the size, hash and hosts that the result and    |
// |              redirects must match.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpRequest.h"
#include "updraft/transfer/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft
{

struct UPDRAFT_TRANSFER_EXPORT DownloadRequest
{
    io::HttpRequest request;               // URL + headers (auth); headers are never persisted
    std::string destPath;                  // final path; data goes to destPath + ".part" until verified
    std::int64_t expectedSize = -1;        // -1 = unknown
    std::string expectedSha256;            // hex (any case); empty = no check (not recommended)
    std::vector<std::string> allowedHosts; // non-empty: every redirect hop must stay on one of these hosts
    bool redirects = true;                 // false: any redirect is a failure
};

} // namespace updraft
