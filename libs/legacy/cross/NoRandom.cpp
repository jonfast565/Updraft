#include "NoRandom.h"

#include <cstdint>
#include <cstring>
#include <sodium.h>

namespace updraft::legacy
{

const char* NoRandom::sourceName()
{
    return "none";
}

std::uint32_t NoRandom::word()
{
    return 0;
}

void NoRandom::fill(void* p, std::size_t n)
{
    std::memset(p, 0, n);
}

void NoRandom::install()
{
    static const randombytes_implementation none = { sourceName, word, nullptr, nullptr, fill, nullptr };

    randombytes_set_implementation(&none);
}

} // namespace updraft::legacy
