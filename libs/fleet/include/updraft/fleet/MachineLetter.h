// +--------------------------------------------------------------------------------------------------+
// | File:        MachineLetter.h                                                                     |
// | Description: What a machine says of its files to some people, over a server that can neither     |
// |              read nor change nor invent it: a SealedLetter that the machine signed inside.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SealedScript.h"
#include "updraft/model/SealedLetter.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// What a machine says of its files to some people, over a server that can neither read nor change nor invent it: a
// SealedLetter that the machine signed inside. Which files they are is its content, and `about` what it belongs to.
class UPDRAFT_FLEET_EXPORT MachineLetter
{
public:
    using Sign = std::function<std::string(std::string_view text)>; // with the machine's key, as DocumentKind::Files

    // The key of the parcel that a machine left for a command.
    static std::string aboutParcel(const std::string& command, const std::string& machine);
    // The queue of its file operations.
    static std::string aboutQueue(const std::string& machine);

    static std::string make(const std::string& about, std::string_view text, const std::vector<std::string>& readers,
                            const Sign& sign, const SealedLetter::Seed& seed); // "" when a key is not whole
    static std::optional<std::string> open(const std::string& about, std::string_view letter,
                                           const SealedScript::Open& with, std::string_view machineKey,
                                           std::string* why);

private:
    static std::string signedText(const std::string& about, std::string_view text);
};

} // namespace updraft::fleet
