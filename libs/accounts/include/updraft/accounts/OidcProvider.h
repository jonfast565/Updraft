// +--------------------------------------------------------------------------------------------------+
// | File:        OidcProvider.h                                                                      |
// | Description: The server's side of one OpenID Connect provider: its addresses and keys, redeeming |
// |              a code, renewing, and signing out.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/BoundedFetch.h"
#include "updraft/accounts/KeySet.h"
#include "updraft/accounts/OidcDiscovery.h"
#include "updraft/accounts/SsoConfig.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::accounts
{

// The server's side of one OpenID Connect provider: its addresses and keys, redeeming a code, renewing, and signing
// out. Every call may block for the length of the fetch limits, so they run on a worker. Thread-safe.
class UPDRAFT_ACCOUNTS_EXPORT OidcProvider
{
public:
    using Fetch = std::function<BoundedFetch::Reply(io::HttpRequest)>;
    using Now = std::function<std::int64_t()>;

    OidcProvider(SsoConfig config, Fetch fetch, Now now)
        : m_config(std::move(config)),
          m_fetch(std::move(fetch)),
          m_now(std::move(now))
    {}

    const SsoConfig& config() const { return m_config; }

    struct Start
    {
        std::string state;
        std::string nonce;
        std::string challenge;
        std::string redirect;
        bool web = false; // back to an https address, not to a program on the person's computer
    };

    std::optional<std::string> authorizeUrl(const Start& s, std::string* why);

    struct Tokens
    {
        enum class Kind
        {
            Ok,
            Refused,
            Unavailable
        } kind = Kind::Unavailable;
        base::Json claims;   // of the verified ID token
        std::string refresh; // "" when none came
        std::string why;     // a fixed phrase
    };

    Tokens redeem(const std::string& code, const std::string& verifier, const std::string& redirect,
                  const std::string& nonce);
    Tokens renew(const std::string& refreshToken, const std::string& subject);
    void revoke(const std::string& refreshToken);
    // Where the browser signs out of the provider; "" when it offers nothing (or has not been asked for its addresses
    // yet).
    std::string signOutUrl() const;

private:
    std::optional<OidcDiscovery> knownDiscovery() const;
    std::optional<KeySet> knownKeys(std::int64_t maxAge) const;
    std::optional<OidcDiscovery> discovery(std::string* why);
    std::optional<KeySet> keys(std::string* why);
    std::optional<KeySet> newKeys(bool* asked, std::string* why);
    std::optional<KeySet> fetchKeys(const std::string& url, std::string* why);
    Tokens exchange(std::string form, const std::optional<std::string>& nonce);
    Tokens check(const std::string& idToken, const std::optional<std::string>& nonce);
    io::HttpRequest post(const OidcDiscovery& d, const std::string& url, std::string form) const;
    static std::string field(const std::string& name, const std::string& value);

    static constexpr std::int64_t kFresh = 3600;  // discovery and keys are asked for again after an hour
    static constexpr std::int64_t kKeyRetry = 60; // an unknown key id fetches the keys at most this often

    SsoConfig m_config;
    Fetch m_fetch;
    Now m_now;
    std::mutex m_fetching;     // one fetch of the addresses or keys at a time; taken before m_lock; guards m_newKeysAt
    mutable std::mutex m_lock; // the fields below; never held during a fetch
    std::optional<OidcDiscovery> m_discovery;
    std::optional<KeySet> m_keys;
    std::int64_t m_discoveredAt = 0;
    std::int64_t m_keysAt = 0;
    std::optional<std::int64_t> m_newKeysAt; // when a token last made it look for new ones
};

} // namespace updraft::accounts
