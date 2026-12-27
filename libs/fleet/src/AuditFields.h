// +--------------------------------------------------------------------------------------------------+
// | File:        AuditFields.h                                                                       |
// | Description: Refuses a page of audit entries with a reason, and bounds its numbers.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace updraft::fleet
{

class AuditFields
{
public:
    static constexpr std::int64_t kMaxId = std::int64_t(1) << 53; // JSON numbers are exact up to here

    template <typename T>
    static std::optional<T> refuse(std::string* why, const char* reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    }
};

} // namespace updraft::fleet
