#include "Measured.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"

namespace updraft::publish
{

std::optional<Measured> Measured::of(const std::string& path)
{
    Measured measured;
    const auto digest = base::Sha256::file(path, &measured.size);

    if (!digest)
    {
        return std::nullopt;
    }

    measured.sha256 = base::Crypto::toHex(*digest);
    return measured;
}

} // namespace updraft::publish
