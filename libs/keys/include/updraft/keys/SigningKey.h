#pragma once
#include "updraft/keys/KeyRing.h"

#include <string>
#include <string_view>

namespace updraft::keys {

// Which key to sign with, without the key itself: none yet, the one saved for a role, or a file someone picked.
class UPDRAFT_KEYS_EXPORT KeyRef {
public:
    KeyRef() = default;
    static KeyRef saved(Role role) { KeyRef r; r.m_kind = Kind::Saved; r.m_role = role; return r; }
    static KeyRef file(std::string path) { KeyRef r; r.m_kind = path.empty() ? Kind::None : Kind::File; r.m_path = std::move(path); return r; }
    bool none() const { return m_kind == Kind::None; }
    bool isSaved() const { return m_kind == Kind::Saved; }
    Role role() const { return m_role; }
    const std::string &path() const { return m_path; }   // "" unless it is a file

private:
    enum class Kind { None, Saved, File };
    Kind m_kind = Kind::None;
    Role m_role = Role::Commands;
    std::string m_path;
};

// An Ed25519 secret key (64 bytes, base64 in a file, in $UPDRAFT_SIGNING_KEY or saved on this computer). On failure `key`
// is empty and `error` says why in one sentence (never the key's content).
class UPDRAFT_KEYS_EXPORT SigningKey {
public:
    std::string key;
    std::string error;
    bool ok() const { return !key.empty(); }

    static SigningKey parse(std::string_view base64);
    static SigningKey load(const KeyRef &which);   // none: $UPDRAFT_SIGNING_KEY, or an error; never the saved one by itself
    // For a command line: the file given, else $UPDRAFT_SIGNING_KEY, else the key saved for `role`.
    static SigningKey find(const std::string &file, Role role);
    // For reading what was sealed to a key: the same order, but of the saved ones all, the retired too. Empty with a reason in `why`.
    static std::vector<std::string> opening(const std::string &file, std::string *why);
    static bool available(const std::string &file);   // whether opening() has anything to try
    static std::string publicKeyOf(std::string_view key);   // raw; "" when it is not a secret key
};

} // namespace updraft::keys
