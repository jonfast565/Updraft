#include "BackupKeys.h"

#include "updraft/base/Crypto.h"
#include "updraft/keys/RecoveryCode.h"
#include "updraft/sealed/SealedBox.h"

#include <cctype>

namespace updraft::keys
{

std::optional<sealed::SealedBox::Keys> BackupKeys::keysOf(const std::string& code)
{
    const auto good = RecoveryCode::read(code);

    if (!good)
    {
        return std::nullopt;
    }

    return sealed::SealedBox::keysFor(base::Crypto::hmacSha256("updraft recovery 1", *good) +
                                      base::Crypto::hmacSha256("updraft recovery 2", *good));
}

} // namespace updraft::keys
