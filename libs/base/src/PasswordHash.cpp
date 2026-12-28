#include "updraft/base/PasswordHash.h"

#include "updraft/base/Crypto.h"

#include <sodium.h>

namespace updraft::base
{

PasswordHash::Cost PasswordHash::cheapest()
{
    return { crypto_pwhash_OPSLIMIT_MIN, crypto_pwhash_MEMLIMIT_MIN };
}

std::string PasswordHash::make(std::string_view password, const Cost& cost)
{
    Crypto::init();

    char out[crypto_pwhash_STRBYTES];

    if (crypto_pwhash_str_alg(out, password.data(), password.size(), cost.operations, cost.memoryBytes,
                              crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        return {};
    }

    return out;
}

bool PasswordHash::matches(const std::string& hash, std::string_view password)
{
    return Crypto::init() && hash.size() < crypto_pwhash_STRBYTES &&
           crypto_pwhash_str_verify(hash.c_str(), password.data(), password.size()) == 0;
}

bool PasswordHash::outdated(const std::string& hash, const Cost& cost)
{
    return Crypto::init() && crypto_pwhash_str_needs_rehash(hash.c_str(), cost.operations, cost.memoryBytes) != 0;
}

} // namespace updraft::base
