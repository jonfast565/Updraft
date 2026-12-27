#include "Measured.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"

namespace updraft::publish
{

std::optional<Measured> Measured::of(const std::string& path)
{
    Measured m;
    const auto digest = base::Sha256::file(path, &m.size);

    if (!digest)
    {
        return std::nullopt;
    }

    m.sha256 = base::Crypto::toHex(*digest);
    return m;
}

} // namespace updraft::publish
