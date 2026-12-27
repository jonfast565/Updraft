// +--------------------------------------------------------------------------------------------------+
// | File:        KeyBackup.h                                                                         |
// | Description: All saved approval keys in one file that only the recovery code opens, so it may    |
// |              lie in a synced folder.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/SavedKey.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::keys
{

// All saved approval keys in one file that only the recovery code opens, so it may lie in a synced folder. Making the
// next one needs only the public half, and so no person.
class UPDRAFT_KEYS_EXPORT KeyBackup
{
public:
    static constexpr std::size_t kMaxBytes = 1024 * 1024;
    // Writes the ring's keys to `file` and reads them back. "" or why not; the file before stays then.
    static std::string write(KeyRing& ring, const std::string& recoveryKey, const std::string& file);
    // Whether the file is a backup for that code and names all keys of the ring, each in its present state.
    static bool covers(const KeyRing& ring, const std::string& recoveryKey, const std::string& file);
    static std::optional<std::vector<KeyRing::Entry>> open(const std::string& file, const std::string& code,
                                                           std::string* why);

private:
    static std::string contents(const std::vector<SavedKey>& keys); // a hash of which keys and states are in it
};

} // namespace updraft::keys
