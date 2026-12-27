// +--------------------------------------------------------------------------------------------------+
// | File:        Attempt.h                                                                           |
// | Description: The last thing that happened to a product.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Export.h"

#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// The last thing that happened to a product.
struct UPDRAFT_LEGACY_EXPORT Attempt
{
    // Started is written before anything runs: found again later, it means the machine stopped halfway.
    // Opened: a person had to finish it, or this system cannot tell how it ended; never counted as installed.
    enum class Result
    {
        None,
        Started,
        Opened,
        Installed,
        Failed,
        Removed
    };
    Result result = Result::None;
    base::Version version;
    base::TimePoint at{};
    std::string message;

    static std::string name(Result r);
    static std::optional<Result> fromName(std::string_view name);
};

} // namespace updraft::legacy
