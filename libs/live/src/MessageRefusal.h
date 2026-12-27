// +--------------------------------------------------------------------------------------------------+
// | File:        MessageRefusal.h                                                                    |
// | Description: Turns down a live channel message with its reason.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <optional>
#include <string>

namespace updraft::live
{

class MessageRefusal
{
public:
    static std::nullopt_t refuse(std::string* err, const char* why)
    {
        if (err)
        {
            *err = why;
        }

        return std::nullopt;
    }
};

} // namespace updraft::live
