#include "Authenticode.h"

#include "Names.h"
#include "TrustCheck.h"
#ifdef _WIN32
#include "updraft/base/Fs.h"
#endif

#ifdef _WIN32
#include <windows.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <algorithm>
#include <cstdio>
#endif

namespace updraft::agent
{

namespace
{

#ifdef _WIN32
std::string failureText(LONG code)
{
    switch (code)
    {
    case TRUST_E_NOSIGNATURE:
        return "the installer is not signed";
    case TRUST_E_BAD_DIGEST:
        return "the installer was changed after it was signed";
    case CERT_E_REVOKED:
        return "the signer's certificate was revoked";
    case CRYPT_E_REVOCATION_OFFLINE:
    case CERT_E_REVOCATION_FAILURE:
        return "whether the signer's certificate was revoked could not be checked";
    default:
        break;
    }

    char hex[16];

    std::snprintf(hex, sizeof hex, "0x%08lX", static_cast<unsigned long>(code));
    return std::string("the installer is not validly signed (") + hex + ")";
}

#endif

}

#ifdef _WIN32
std::string Authenticode::check(const std::string& file, const std::string& subject)
{
    const std::wstring path = base::Fs::path(file).make_preferred().wstring();
    const TrustCheck trust(path);

    if (trust.result() != ERROR_SUCCESS)
    {
        return failureText(trust.result());
    }

    PCCERT_CONTEXT cert = trust.signer();

    if (!cert)
    {
        return "who signed the installer could not be read";
    }

    const std::string name = Names::common(cert);

    if (!subject.empty() && (subject == name || subject == Names::whole(cert)))
    {
        return {};
    }

    return "the installer is signed by " + (name.empty() ? std::string("(unknown)") : name) + ", not the " + subject +
           " the manifest names";
}

#else
std::string Authenticode::check(const std::string&, const std::string&)
{
    return "Windows signatures can only be checked on Windows";
}

#endif

} // namespace updraft::agent
