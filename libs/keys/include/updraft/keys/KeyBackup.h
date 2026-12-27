#pragma once
#include "updraft/keys/KeyRing.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::keys
{

// What a person writes down once: the secret that opens every backup made for it. 32 letters and digits and 4 that catch a typo,
// in groups of four; I, L, O and U are left out, and 0/O and 1/I/L are read as the same.
class UPDRAFT_KEYS_EXPORT RecoveryCode
{
public:
    static std::string make();
    static std::optional<std::string> read(std::string_view typed); // as make() wrote it; nullopt when it can't be one
    static std::string publicKey(const std::string& code);          // what backups are sealed to: it opens nothing
};

// All saved approval keys in one file that only the recovery code opens, so it may lie in a synced folder. Making the next one needs only
// the public half, and so no person.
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
