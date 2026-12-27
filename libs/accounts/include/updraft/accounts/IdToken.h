#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/base/Json.h"
#include "updraft/tls_openssl/JwsKey.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::accounts
{

// The keys an identity provider publishes (a JWK set, RFC 7517). Only RSA and P-256 signing keys are kept; other kinds are
// skipped, a broken one of these kinds refuses the whole set.
class UPDRAFT_ACCOUNTS_EXPORT KeySet
{
public:
    static std::optional<KeySet> parse(std::string_view json, std::string* why);
    // By id; without one only when there is a single key to choose.
    const tls::JwsKey* find(const std::optional<std::string>& kid) const;

    std::size_t size() const { return m_keys.size(); }

private:
    struct Entry
    {
        std::optional<std::string> kid;
        tls::JwsKey key;
    };

    static bool addKey(const base::Json& k, std::vector<Entry>* out, std::string* why);
    std::vector<Entry> m_keys;
};

// Checks an ID token (OpenID Connect Core 3.1.3.7). The signature is verified over the token's own bytes before the claims
// are parsed, with the algorithm the key has; the token's "alg" must agree and chooses nothing.
class UPDRAFT_ACCOUNTS_EXPORT IdToken
{
public:
    struct Expect
    {
        std::string issuer, clientId;
        std::optional<std::string> nonce; // required at sign-in; a renewed token carries none
        std::int64_t now = 0;             // Unix seconds
        std::int64_t skew = 60;
    };

    struct Result
    {
        std::optional<base::Json> claims; // nullopt: refused
        std::string why;                  // a fixed phrase, no token contents
        bool unknownKey = false;          // the provider may have new keys
    };

    static constexpr std::size_t kMaxBytes = 64 * 1024;
    static Result verify(std::string_view token, const KeySet& keys, const Expect& expect);

private:
    static Result refuse(std::string why, bool unknownKey = false)
    {
        return { std::nullopt, std::move(why), unknownKey };
    }

    static std::string checkClaims(const base::Json& c, const Expect& e);
    static std::string checkAudience(const base::Json& c, const std::string& clientId);
    static std::string checkTimes(const base::Json& c, const Expect& e);
};

} // namespace updraft::accounts
