// +--------------------------------------------------------------------------------------------------+
// | File:        KeySet.h                                                                            |
// | Description: The keys an identity provider publishes (a JWK set, RFC 7517).                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/base/Json.h"
#include "updraft/tls_openssl/JwsKey.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::accounts
{

// The keys an identity provider publishes (a JWK set, RFC 7517). Only RSA and P-256 signing keys are kept; other kinds
// are skipped, a broken one of these kinds refuses the whole set.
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

} // namespace updraft::accounts
