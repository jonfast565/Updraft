// +--------------------------------------------------------------------------------------------------+
// | File:        CommandDoor.h                                                                       |
// | Description: The door signed commands come in by, on the agent and on the clients for old        |
// |              systems: each envelope is checked, the serial of one that is let in is kept before  |
// |              it runs, and a refusal is told once.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/model/Trust.h"

#include <cstddef>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace updraft::fleet
{

// The door signed commands come in by, on the agent and on the clients for old systems: each envelope is checked, the
// serial of one that is let in is kept before it runs, and a refusal is told once. One that only the owner's switch
// keeps out uses its serial up, too: turning that on runs nothing old. Where the serials are kept is the caller's.
class UPDRAFT_FLEET_EXPORT CommandDoor
{
public:
    static constexpr std::size_t kMaxRefusals = 32;
    using Save = std::function<bool(
        const Command&, bool runs)>; // with the serials as they are now. Not `runs`: only its serial is used up

    // The command, when it may run now. `save` false: it stays out, and the serials are as before, or it could run
    // twice.
    static VerifiedCommand admit(std::string_view envelope, const Trust& trust, const CommandContext& ctx,
                                 Serials* single, Serials* byTwoPeople, const Save& save);
    // The report of a refusal, once per envelope; nullopt when there is nothing (more) to say. Reporting makes the
    // server answer, and it may answer with the same command, so this is what keeps the two from going round for ever.
    std::optional<base::Json> refusal(const VerifiedCommand& v, const std::string& machine, std::string_view envelope,
                                      base::TimePoint now);
    // What the server has to know to send only commands that could run: the serials used, and the envelopes refused
    // since the start.
    void describe(base::Json* report, const Serials& single, const Serials& byTwoPeople) const;

private:
    bool remember(std::string_view envelope, base::TimePoint now);

    std::deque<std::pair<std::string, base::TimePoint>> m_refused; // SHA-256 of the envelope, when
};

} // namespace updraft::fleet
