#include "updraft/model/KeyFingerprint.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;

std::string KeyFingerprint::of(std::string_view rawPublicKey)
{
    return Crypto::sha256Hex(rawPublicKey);
}

bool KeyFingerprint::valid(std::string_view f)
{
    const auto matches = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return f.size() == kLength && std::all_of(f.begin(), f.end(), matches);
}

std::string KeyFingerprint::shortForm(std::string_view f)
{
    return std::string(f.substr(0, 16));
}

} // namespace updraft
