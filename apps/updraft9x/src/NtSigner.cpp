#include "NtSigner.h"

#include "Check.h"
#include "NtFeatures.h"
#include "SystemDll.h"
#include "Trust.h"

#include <cstdio>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

namespace updraft::win9x
{

bool NtSigner::there()
{
    return Trust::get() != nullptr;
}

std::string NtSigner::problem(const std::string& file, const std::string& subject)
{
    const Trust* trust = Trust::get();

    if (!trust)
    {
        return "Windows cannot check who signed it";
    }

    wchar_t path[MAX_PATH] = {};

    if (MultiByteToWideChar(CP_ACP, 0, file.c_str(), -1, path, MAX_PATH) == 0)
    {
        return "Windows cannot check who signed it";
    }

    const Check check(*trust, path);

    if (check.result() != ERROR_SUCCESS)
    {
        char code[16];

        std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(check.result()));
        return check.result() == TRUST_E_NOSIGNATURE ? "The installer is not signed"
                                                     : std::string("Its signature is not good here (") + code + ")";
    }

    const PCCERT_CONTEXT cert = check.signer();
    char oid[] = szOID_COMMON_NAME;
    char name[512] = {};
    char whole[1024] = {};

    if (cert)
    {
        trust->name(cert, CERT_NAME_ATTR_TYPE, 0, oid, name, sizeof name);
    }

    if (cert)
    {
        trust->whole(X509_ASN_ENCODING, &cert->pCertInfo->Subject, CERT_X500_NAME_STR | CERT_NAME_STR_REVERSE_FLAG,
                     whole, sizeof whole);
    }

    if (!subject.empty() && (subject == name || subject == whole))
    {
        return {};
    }

    return std::string("It is signed by ") + (name[0] ? name : "somebody unknown") + ", not by " + subject;
}

} // namespace updraft::win9x
