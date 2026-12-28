// +--------------------------------------------------------------------------------------------------+
// | File:        RelayVia.h                                                                          |
// | Description: Which live transport machine and console use in a session suite, chosen by an       |
// |              environment variable.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Which transports a session suite uses: UPDRAFT_TEST_RELAY="<machine>,<console>", each websocket, sse or poll. The
// same suites run once for each choice in tests/CMakeLists.txt. Unset: whatever works, which is a WebSocket.
#include "updraft/live/Transport.h"
#include "updraft/live/Transports.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace updraft::test
{

class RelayVia
{
public:
    static std::vector<live::Transport> of(bool agent)
    {
        const char* e = std::getenv("UPDRAFT_TEST_RELAY");
        const std::string both = e ? e : "";
        const auto comma = both.find(',');
        const auto t = comma == std::string::npos
                           ? std::nullopt
                           : live::Transports::fromName(agent ? both.substr(0, comma) : both.substr(comma + 1));

        return t ? std::vector{ *t } : std::vector<live::Transport>();
    }
};

} // namespace updraft::test
