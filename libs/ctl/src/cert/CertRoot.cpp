#include "CertRoot.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <string>

using namespace updraft;
using base::Crypto;
using base::Fs;
using certs::Issuer;

int CertRoot::run() const
{
    const std::string name = word(1);
    const std::string out = m_p.isSet("out") ? m_p.value("out") : "root.pem";
    const std::string keyOut = m_p.isSet("key-out") ? m_p.value("key-out") : "root.key";
    std::string why;
    const auto currentValidity = validity(kRootDays, &why);

    if (name.empty() || !currentValidity)
    {
        return bad(why.empty() ? "root needs the fleet's name" : why);
    }

    for (const std::string& f : { out, keyOut })
    {
        if (Fs::existsAny(f))
        {
            return fail(f + " is there already; it is left as it is");
        }
    }

    const auto pair = Crypto::generateKeyPair();
    const auto root = Issuer::makeRoot(name, pair.secretKey, *currentValidity, &why);

    if (!root)
    {
        return fail(why);
    }

    if (!Fs::writeFileAtomic(keyOut, Crypto::toBase64(pair.secretKey) + "\n", Fs::Access::Private, &why) ||
        !Fs::writeFileAtomic(out, root->pem(), Fs::Access::KeepOrShared, &why))
    {
        return fail(why);
    }

    m_w.out
        << "root certificate: " << out << ", until " << day(root->until())
        << ". Every machine and console gets this file\n"
        << "its private key: " << keyOut
        << ". Keep it and a copy offline. Anyone who has it controls the fleet; without it no account can be added or renewed\n";
    return kOk;
}
