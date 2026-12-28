#include "updraft/legacy/RandomPool.h"

#include <algorithm>
#include <cstring>
#include <sodium.h>

namespace updraft::legacy
{

// The key so far is mixed into every new one, so nothing added can make it worse.
void RandomPool::add(const void* data, std::size_t size)
{
    crypto_generichash_state hash;
    Key next;
    const std::uint64_t length = size;

    crypto_generichash_init(&hash, m_key.data(), m_key.size(), next.size());
    crypto_generichash_update(&hash, reinterpret_cast<const unsigned char*>(&length), sizeof length);

    if (size > 0)
    {
        crypto_generichash_update(&hash, static_cast<const unsigned char*>(data), size);
    }

    crypto_generichash_final(&hash, next.data(), next.size());
    m_key = next;
    sodium_memzero(next.data(), next.size());
}

void RandomPool::trust(const void* data, std::size_t size)
{
    add(data, size);

    if (size >= m_key.size())
    {
        m_counted = kEnough;
    }
}

void RandomPool::timing(std::uint64_t ticks)
{
    add(&ticks, sizeof ticks);

    const std::uint64_t step = ticks - m_last;

    m_last = ticks;

    if (std::find(m_steps.begin(), m_steps.end(), step) != m_steps.end())
    {
        return;
    }

    m_steps[m_next++ % m_steps.size()] = step;
    m_counted = std::min(m_counted + 1, kEnough);
}

bool RandomPool::stir(const std::function<std::uint64_t()>& clock, int rounds)
{
    std::array<unsigned char, 4096> field{};

    for (int i = 0; i < rounds && !ready(); ++i)
    {
        for (int k = 0; k <= m_key[0] % 16; ++k)
        {
            field[(m_key[1] * 16u + unsigned(k) * 257u) % field.size()] ^= m_key[2]; // memory and its caches take part
        }

        timing(clock());
    }

    add(field.data(), field.size());
    return ready();
}

bool RandomPool::fill(void* to, std::size_t size)
{
    if (!ready())
    {
        return false;
    }

    static constexpr unsigned char kNonce[crypto_stream_chacha20_NONCEBYTES] = {};
    unsigned char* out = static_cast<unsigned char*>(to);
    while (size > 0)
    {
        // each block of numbers replaces the key it came from: what was handed out cannot be worked out later
        unsigned char block[32 + 256];

        crypto_stream_chacha20(block, sizeof block, kNonce, m_key.data());
        std::memcpy(m_key.data(), block, m_key.size());

        const std::size_t n = std::min<std::size_t>(size, 256);

        std::memcpy(out, block + 32, n);
        sodium_memzero(block, sizeof block);
        out += n;
        size -= n;
    }

    return true;
}

} // namespace updraft::legacy
