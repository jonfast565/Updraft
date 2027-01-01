// +--------------------------------------------------------------------------------------------------+
// | File:        SealedFileJob.h                                                                     |
// | Description: Opens the file operation of a file-job command, for every machine, also the old     |
// |              ones, and for whoever approves it.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/FileJob.h"
#include "updraft/fleet/SealedScript.h"

#include <optional>
#include <string>

namespace updraft::fleet
{

// Opens the file operation of a file-job command, for every machine, also the old ones, and for whoever approves it.
class UPDRAFT_FLEET_EXPORT SealedFileJob
{
public:
    using Open = SealedScript::Open;

    static std::string about(const Command& c) { return "file-job\n" + c.id + "\n" + c.account; }

    static std::optional<FileJob> open(const Command& c, const Open& with, std::string* why);
    // For the machine that does it: fills in the operation, with the places of this system. "" when it may go on, else
    // the refusal code: sealed-key (not for this machine's key, or damaged), file-job (made for a newer client) or
    // no-place (this system has no such folder).
    static std::string openIn(Command* c, const std::string& system, const Open& with, std::string* why);
    static std::string openIn(Command* c, const files::Places::Find& places, const Open& with, std::string* why);
};

} // namespace updraft::fleet
