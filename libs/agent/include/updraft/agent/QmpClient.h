// +--------------------------------------------------------------------------------------------------+
// | File:        QmpClient.h                                                                         |
// | Description: Sends one command to QEMU's control socket and reads the answer, limited in size    |
// |              and time.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// QEMU's control socket (QMP): one command, one answer. What comes back is a guest's word as much as QEMU's, so an
// answer is limited in size and time.

#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"

#include <string>
#include <string_view>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT QmpClient
{
public:
    struct Answer
    {
        enum State
        {
            Gone,
            Silent,
            Said
        }; // nobody has the socket open: the VM is off | no answer that can be read | an answer

        State state = Silent;
        base::Json result; // what the command returned
        std::string error; // QEMU's own words, or what went wrong here
    };

    static Answer ask(const std::string& socket, const std::string& command, const base::Json& arguments);
    static bool fits(const std::string& socket); // the system allows a socket's path about 100 characters
    // One line from QEMU: an answer in *out, or false for a greeting, an event or anything else that is not one.
    static bool read(std::string_view line, Answer* out);

    static constexpr std::size_t kMaxLine = 1 << 20;
    static constexpr int kTimeoutMs = 10 * 1000;
};

} // namespace updraft::agent
