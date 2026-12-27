// +--------------------------------------------------------------------------------------------------+
// | File:        KnownFleet.h                                                                        |
// | Description: The fleet this computer works for: its root certificate, chosen once by a person    |
// |              and never taken from a server, and the newest trust file of that root.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Certificate.h"
#include "updraft/keys/Export.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/Trust.h"

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::keys
{

// The fleet this computer works for: its root certificate, chosen once by a person and never taken from a server, and
// the newest trust file of that root. Nothing in it is secret. Safe to use from several threads.
class UPDRAFT_KEYS_EXPORT KnownFleet
{
public:
    explicit KnownFleet(std::string file); // "" keeps it in memory

    static KnownFleet& shared(); // in memory, until useSystem()
    static void useSystem();     // once, in main(): the user's own
    static void use(std::unique_ptr<KnownFleet> fleet);
    static std::string systemFile();

    std::string problem() const;                    // the file can't be read, and why; then nobody is known
    std::optional<certs::Certificate> root() const; // the one that counts now: the chosen one, or one that followed it
    std::vector<certs::Certificate>
    roots() const; // every one since the chosen one: what somebody approved under an older one can still be checked
    // Another root than before starts afresh: accounts of the old fleet count no longer.
    bool setRoot(const certs::Certificate& root, std::string* why);
    Trust trust() const; // without a root it trusts nothing
    // Takes a trust file from wherever it was found, if this root approved it. An older one than the one known changes
    // nothing.
    Trust::Taken take(std::string_view json, std::string_view sig, std::string* why, std::string_view roots = {});
    // The key that waits on this computer approves from the moment the trust file lists its certificate. False with ""
    // in *why: none waits, or it is not listed yet.
    bool switchToNewKey(KeyRing& ring, std::string* why) const;
    std::optional<Account> holder(std::string_view publicKey) const; // whose key that is, 32 raw bytes

private:
    static std::unique_ptr<KnownFleet>& current();

    // The roots that followed the one with this key, up to the one it moved to; none when `roots` can't be read.
    static std::optional<std::vector<certs::Certificate>> rootsAfter(std::string_view key, std::string_view roots);

    void load();
    bool save(const certs::Certificate& root, const std::vector<certs::Certificate>& later, const Trust& trust,
              std::string* why) const;

    mutable std::mutex m_mutex;
    std::string m_file;
    std::string m_problem;
    std::optional<certs::Certificate> m_root;
    std::vector<certs::Certificate> m_later; // the roots that followed it
    Trust m_trust;
};

} // namespace updraft::keys
