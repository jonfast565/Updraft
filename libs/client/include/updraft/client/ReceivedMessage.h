// +--------------------------------------------------------------------------------------------------+
// | File:        ReceivedMessage.h                                                                   |
// | Description: A message a publisher sent to the people at this machine, as the agent has it.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/client/Export.h"
#include "updraft/fleet/UserMessage.h"

#include <string>
#include <vector>

namespace updraft::client
{

// A message a publisher sent to the people at this machine, as the agent has it.
struct UPDRAFT_CLIENT_EXPORT ReceivedMessage
{
    std::string id;
    std::string by;
    fleet::UserMessage message;
    base::TimePoint sent{};

    static std::vector<ReceivedMessage> read(const base::Json& list); // what can't be read is left out
};

} // namespace updraft::client
