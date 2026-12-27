// +--------------------------------------------------------------------------------------------------+
// | File:        CommandCodec.h                                                                      |
// | Description: Writes commands as compact JSON and reads them back, with a size limit for each     |
// |              action.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/Netboot.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

class UPDRAFT_FLEET_EXPORT CommandCodec
{
public:
    static constexpr std::size_t kMaxPayloadBytes = 65536; // a run-script, netboot or macro command, bodies included
    static constexpr std::size_t kMaxSealedBytes =
        192 * 1024; // a run-script whose script is sealed: base64, and a key for each machine
    static constexpr std::size_t kMaxPlainBytes = 8192; // every other command (and so its list of named machines)

    static std::size_t limitFor(CommandAction a)
    {
        return a == CommandAction::RunScript || a == CommandAction::Netboot || a == CommandAction::Macro
                   ? kMaxPayloadBytes
                   : kMaxPlainBytes;
    }

    static std::string encode(const Command& c); // compact JSON, sorted keys
    static std::optional<Command> decode(std::string_view json, std::string* why = nullptr);
    static bool validId(std::string_view id);
    static std::string actionName(CommandAction a);
    static std::optional<CommandAction> actionFromName(std::string_view name);

private:
    static bool readTimes(const base::Json& o, Command* c, std::string* why);
    static bool readSealedTargets(const Command& c, std::string* why);
    static bool readTargets(const base::Json& o, Command* c, std::string* why);
    static bool readLicense(const base::Json& o, Command* c, std::string* why);
    static bool readNetboot(const base::Json& o, Command* c, std::string* why);
    static bool readPackages(const base::Json& o, Command* c, std::string* why);
    static bool readVms(const base::Json& o, Command* c, std::string* why);
    static bool readCollect(const base::Json& o, Command* c, std::string* why);
    static bool readWake(const base::Json& o, Command* c, std::string* why);
    static bool readMessage(const base::Json& o, Command* c, std::string* why);
    static bool readLocalAccount(const base::Json& o, Command* c, std::string* why);
    static bool readSchedule(const base::Json& o, Command* c, std::string* why);
    static bool readJob(const base::Json& o, Command* c, std::string* why);
    static bool readDesktop(const base::Json& o, Command* c, std::string* why);
    static base::Json fetchJson(const Fetch& f);
    static void setPayload(const Command& c, base::Json* json);
    static void setTargets(const Command& c, base::Json* json);
    static bool readAction(const base::Json& o, Command* c, std::string* why);
    static bool readHeader(const base::Json& o, Command* c, std::string* why);
};

} // namespace updraft::fleet
