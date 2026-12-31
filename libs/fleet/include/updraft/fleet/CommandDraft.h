// +--------------------------------------------------------------------------------------------------+
// | File:        CommandDraft.h                                                                      |
// | Description: A command that somebody without a key proposes, for a person to look at, sign and   |
// |              send.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"

namespace updraft::fleet
{

// A command that somebody without a key proposes, for a person to look at, sign and send. It is no command: it has no
// signature and no serial, and its account is kNobody, which no trust file can hold a key for here. Whoever signs makes
// a new command of what it asks for (CommandBuilder::again).
class UPDRAFT_FLEET_EXPORT CommandDraft
{
public:
    static constexpr const char* kNobody = "draft";
    static constexpr int kMostMinutes = 30 * 24 * 60;

    // `wanted`: what a command's payload says, without who, when and serial: {"action", ..., "all" or "machines" or
    // "host_groups"}.
    static std::optional<Command> read(const base::Json& wanted, const std::string& id, int validMinutes,
                                       base::TimePoint now, std::string* why);
    // One that comes from a server, and is taken for nothing it isn't.
    static std::optional<Command> open(std::string_view payload, std::string* why);

private:
    static std::string problem(const Command& c);
};

} // namespace updraft::fleet
