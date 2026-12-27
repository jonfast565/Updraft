// +--------------------------------------------------------------------------------------------------+
// | File:        Wire.h                                                                              |
// | Description: Encodes and decodes the binary messages for managing a machine's services,          |
// |              processes and logs.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Messages.h"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace updraft::manage
{

class UPDRAFT_MANAGE_EXPORT Wire
{
public:
    using M = Messages;
    using Any = std::variant<M::Ready, M::Ping, M::List, M::Act, M::End, M::ReadLog, M::StopLog, M::Ack, M::Welcome,
                             M::Services, M::Processes, M::Sources, M::Lines, M::Done, M::Pong, M::Bye, M::Progress,
                             M::FinishLog>;
    static std::string encode(const Any& m);
    static std::optional<Any> decode(std::string_view bytes);
};

} // namespace updraft::manage
