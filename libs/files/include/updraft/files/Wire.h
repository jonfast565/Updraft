// +--------------------------------------------------------------------------------------------------+
// | File:        Wire.h                                                                              |
// | Description: Encodes and decodes the messages of a session with files.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"
#include "updraft/files/Messages.h"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace updraft::files
{

// Encodes and decodes the messages of a session with files.
class UPDRAFT_FILES_EXPORT Wire
{
public:
    using M = Messages;
    using Any =
        std::variant<M::Ready, M::Ping, M::Page, M::There, M::Measure, M::Inspect, M::Peek, M::Find, M::Add, M::Alter,
                     M::Welcome, M::Paged, M::Present, M::Measured, M::Inspected, M::Part, M::Found, M::Done, M::Rows,
                     M::Pong, M::Want, M::Offer, M::Go, M::Bytes, M::Took, M::Stop, M::Ack, M::Bye>;
    static std::string encode(const Any& m);
    static std::optional<Any> decode(std::string_view bytes);
};

} // namespace updraft::files
