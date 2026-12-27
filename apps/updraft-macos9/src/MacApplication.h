// +--------------------------------------------------------------------------------------------------+
// | File:        MacApplication.h                                                                    |
// | Description: A vendor's installer, unpacked from its MacBinary file and opened.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"

#include <Files.h>
#include <string>

namespace updraft::macos9
{

// A vendor's installer, unpacked from its MacBinary file and opened. Mac OS 9 does not say how it ends.
class MacApplication
{
public:
    static legacy::RunResult open(const legacy::RunRequest& request);
    static legacy::RunResult start(FSSpec application); // one that is on this Mac

    // The file wrapped as MacBinary, with both its forks. "" when it is there whole.
    static std::string unpack(const std::string& from, const FSSpec& to, bool applicationOnly);
};

} // namespace updraft::macos9
