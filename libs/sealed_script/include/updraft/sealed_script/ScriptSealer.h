// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptSealer.h                                                                      |
// | Description: Makes and opens what a command carries as a SealedLetter: the script of a           |
// |              run-script command, the file operation of a file-job.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/SealedFileJob.h"
#include "updraft/fleet/SealedScript.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/model/Trust.h"
#include "updraft/sealed_script/Export.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::sealed_script
{

// Makes and opens what a command carries as a SealedLetter: the script of a run-script command, the file operation of a
// file-job. Only the machines it is for, whoever signs it, and those who may sign it as the second person can read it.
// It is tied to the command and the account, so it opens in no other one.
class UPDRAFT_SEALED_SCRIPT_EXPORT ScriptSealer
{
public:
    static constexpr std::size_t kMaxMachines = 256;
    static constexpr std::size_t kMaxPeople = 64;

    struct Machine
    {
        std::string id;
        std::string key;
    }; // key: 32 raw bytes

    // `c` has its account and its script or file operation. These stay, for the caller's own use; they are not in the
    // encoded command. `people`: more keys that may read it. What a file operation gets from the machines is for
    // whoever seals it, when it names nobody.
    static fleet::BuiltCommand seal(fleet::Command c, const std::vector<Machine>& machines,
                                    const std::vector<std::string>& people, std::string_view mySecret);
    // The script of a command whose signature was checked, or of one that waits for a second signature.
    static std::optional<fleet::Script> open(const fleet::Command& c, std::string_view mySecret, std::string* why);
    static std::optional<fleet::FileJob> openFileJob(const fleet::Command& c, std::string_view mySecret,
                                                     std::string* why);
    // Whoever may sign such a command, by the trust file: the second person has to be able to read it.
    static std::vector<std::string> approvers(const Trust& trust, base::TimePoint now,
                                              fleet::CommandAction action = fleet::CommandAction::RunScript);

private:
    static fleet::SealedScript::Open with(std::string_view mySecret);
    static std::string letter(fleet::Command* c, const std::vector<std::string>& readers, std::string_view mySecret);
    static void addValidKeys(const Account& account, base::TimePoint now, std::vector<std::string>* keys);
};

} // namespace updraft::sealed_script
