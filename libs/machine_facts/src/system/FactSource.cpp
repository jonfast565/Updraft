#include "FactSource.h"

#if defined(_WIN32)
#include "WindowsFacts.h"
#elif defined(__APPLE__)
#include "MacFacts.h"
#elif defined(__HAIKU__)
#include "HaikuFacts.h"
#else
#include "LinuxFacts.h"
#endif

namespace updraft::agent
{

const FactSource& FactSource::here()
{
#if defined(_WIN32)
    static const WindowsFacts facts;
#elif defined(__APPLE__)
    static const MacFacts facts;
#elif defined(__HAIKU__)
    static const HaikuFacts facts;
#else
    static const LinuxFacts facts;
#endif

    return facts;
}

std::string FactSource::macText(const unsigned char* six)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;

    for (int i = 0; i < 6; ++i)
    {
        if (i)
        {
            out += ':';
        }

        out += kHex[six[i] >> 4];
        out += kHex[six[i] & 15];
    }

    return out;
}

std::string FactSource::addressText(const void* four)
{
    const auto* b = static_cast<const unsigned char*>(four);

    return std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." + std::to_string(b[3]);
}

} // namespace updraft::agent
