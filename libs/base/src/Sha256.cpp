#include "updraft/base/Sha256.h"

#include "SodiumBytes.h"
#include "updraft/base/Crypto.h"

#include <sodium.h>

namespace updraft::base
{

struct Sha256::State
{
    crypto_hash_sha256_state st;
};

Sha256::Sha256()
    : d(std::make_unique<State>())
{
    Crypto::init();
    crypto_hash_sha256_init(&d->st);
}

Sha256::~Sha256() = default;

void Sha256::add(std::string_view data)
{
    crypto_hash_sha256_update(&d->st, SodiumBytes::u(data), data.size());
}

std::string Sha256::finish()
{
    std::string text(crypto_hash_sha256_BYTES, '\0');

    crypto_hash_sha256_final(&d->st, SodiumBytes::u(text));
    return text;
}

} // namespace updraft::base
