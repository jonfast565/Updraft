// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalKey.h                                                                       |
// | Description: An Ed25519 secret key (64 bytes, base64 in a file, in $UPDRAFT_APPROVAL_KEY or      |
// |              saved on this computer).                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Secret.h"
#include "updraft/keys/Export.h"
#include "updraft/keys/KeyRef.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::keys
{

// An Ed25519 secret key (64 bytes, base64 in a file, in $UPDRAFT_APPROVAL_KEY or saved on this computer). On failure
// `key` is empty and `error` says why in one sentence (never the key's content).
class UPDRAFT_KEYS_EXPORT ApprovalKey
{
public:
    std::string key;
    std::string error;

    ~ApprovalKey() { base::Secret::wipe(key); } // copies are their holder's

    bool ok() const { return !key.empty(); }

    static ApprovalKey parse(std::string_view base64);
    static ApprovalKey
    load(const KeyRef& which); // none: $UPDRAFT_APPROVAL_KEY, or an error; never the saved one by itself
    // For a command line: the file given, else $UPDRAFT_APPROVAL_KEY, else the saved one.
    static ApprovalKey find(const std::string& file);
    // For reading what was sealed to a key: the same order, but of the saved ones all, the retired too. Empty with a
    // reason in `why`.
    static std::vector<std::string> opening(const std::string& file, std::string* why);
    static bool available(const std::string& file);       // whether opening() has anything to try
    static std::string publicKeyOf(std::string_view key); // raw; "" when it is not a secret key

private:
    static std::string fromEnvironment();
};

} // namespace updraft::keys
