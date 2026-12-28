#include "updraft/model/Rollout.h"

#include "updraft/base/Crypto.h"

#include <cstdint>
#include <string>

namespace updraft
{

int Rollout::bucket(std::string_view machineId, std::string_view product, std::string_view version)
{
    std::string key;

    key.append(machineId).append(1, ':').append(product).append(1, ':').append(version);

    const std::string hash = base::Crypto::sha256(key);

    const auto byte = [&](int i)
    {
        return std::uint32_t(static_cast<unsigned char>(hash[size_t(i)]));
    };

    const std::uint32_t v = (byte(0) << 24) | (byte(1) << 16) | (byte(2) << 8) | byte(3);

    return int(v % 100u);
}

} // namespace updraft
