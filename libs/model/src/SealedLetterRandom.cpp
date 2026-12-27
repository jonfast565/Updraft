// A file of its own, so that the programs for old systems, which have no random source fit for this, are built without
// it.
#include "updraft/model/SealedLetter.h"

#include "updraft/base/Crypto.h"

namespace updraft
{

using base::Crypto;

SealedLetter::Seed SealedLetter::random()
{
    return [](std::string_view, std::string_view)
    {
        return Crypto::randomBytes(kSeedBytes);
    };
}

} // namespace updraft
