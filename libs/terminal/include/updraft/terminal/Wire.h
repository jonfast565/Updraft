// +--------------------------------------------------------------------------------------------------+
// | File:        Wire.h                                                                              |
// | Description: Encodes and decodes the messages of a terminal session and bounds its screen size.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal/Export.h"
#include "updraft/terminal/Messages.h"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace updraft::terminal
{

class UPDRAFT_TERMINAL_EXPORT Wire
{
public:
    using Any = std::variant<Messages::Ready, Messages::Resize, Messages::Input, Messages::Ping, Messages::Welcome,
                             Messages::Output, Messages::Pong, Messages::Exit, Messages::Ack, Messages::Bye>;
    static std::string encode(const Any& m);
    static std::optional<Any> decode(std::string_view bytes);

    static bool validSize(int cols, int rows)
    {
        return cols >= 2 && cols <= Messages::kMaxCols && rows >= 1 && rows <= Messages::kMaxRows;
    }
};

} // namespace updraft::terminal
