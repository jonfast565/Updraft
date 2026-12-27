// A file of its own, so that the programs for old systems, which have no random source fit for this, are built without
// it.
#include "updraft/fleet/SessionGrant.h"

#include "updraft/base/Crypto.h"

namespace updraft::fleet
{

using base::Crypto;

std::string SessionGrant::newSession()
{
    return Crypto::toHex(Crypto::randomBytes(16));
}

} // namespace updraft::fleet
