// +--------------------------------------------------------------------------------------------------+
// | File:        Incoming.h                                                                          |
// | Description: A line as the client reads it: an event, a response to `id`, or nothing it can use. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ipc/Export.h"
#include "updraft/ipc/Reply.h"

#include <cstdint>
#include <string>

namespace updraft::ipc
{

// A line as the client reads it: an event, a response to `id`, or nothing it can use.
struct UPDRAFT_IPC_EXPORT Incoming
{
    enum class Kind
    {
        Event,
        Response,
        Ignored
    } kind = Kind::Ignored;
    std::string event;
    base::Json params = base::Json::Object();
    std::int64_t id = -1;
    Reply reply;
};

} // namespace updraft::ipc
