// +--------------------------------------------------------------------------------------------------+
// | File:        Transport.h                                                                         |
// | Description: How the live channel's hints travel: WebSocket, server-sent events or long polling. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Export.h"

namespace updraft::live
{

enum class Transport
{
    WebSocket,
    Events,
    Poll
}; // best first

} // namespace updraft::live
