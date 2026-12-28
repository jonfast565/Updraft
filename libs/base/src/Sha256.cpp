#include "updraft/base/Sha256.h"

#include "SodiumBytes.h"
#include "updraft/base/Crypto.h"

#include <sodium.h>
#include <fstream>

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

std::optional<std::string> Sha256::file(const std::string& path, std::int64_t* size)
{
    std::ifstream f(path, std::ios::binary);

    if (!f)
    {
        return std::nullopt;
    }

    Sha256 hash;
    std::string buf(1 << 20, '\0');
    std::int64_t total = 0;

    while (f)
    {
        f.read(buf.data(), std::streamsize(buf.size()));

        if (f.bad())
        {
            return std::nullopt;
        }

        hash.add(std::string_view(buf.data(), size_t(f.gcount())));
        total += f.gcount();
    }

    if (size)
    {
        *size = total;
    }

    return hash.finish();
}

} // namespace updraft::base
