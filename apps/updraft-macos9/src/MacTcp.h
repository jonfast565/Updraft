// +--------------------------------------------------------------------------------------------------+
// | File:        MacTcp.h                                                                            |
// | Description: TCP through the MacTCP driver, which Mac OS 9 still answers for older programs.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::macos9
{

// TCP through the MacTCP driver, which Mac OS 9 still answers for older programs. Everything is asked for without
// waiting, and
// `idle` runs until the answer is there; false gives up.
class MacTcp
{
public:
    using Idle = std::function<bool()>;
    static std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, int patience, const Idle& idle,
                                                   std::string* why);

private:
    static std::optional<std::uint32_t> address(const std::string& server, int patience, const Idle& idle);
};

} // namespace updraft::macos9
