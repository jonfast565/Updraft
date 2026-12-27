#include "updraft/model/AccountCertificate.h"

#include "updraft/model/KeyFingerprint.h"

namespace updraft
{

std::string AccountCertificate::fingerprint() const
{
    return KeyFingerprint::of(key);
}

} // namespace updraft
