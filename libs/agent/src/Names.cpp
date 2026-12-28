#include "Names.h"

#ifdef _WIN32
#include <windows.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <algorithm>
#include <cstdio>
#endif
#include <string>

namespace updraft::agent
{

#ifdef _WIN32
std::string Names::utf8(const std::wstring& w)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(std::max(n, 0)), '\0');

    if (n > 0)
    {
        WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
    }

    return out;
}

std::string Names::common(PCCERT_CONTEXT cert)
{
    char oid[] = szOID_COMMON_NAME;

    const auto get = [&](wchar_t* to, DWORD n)
    {
        return CertGetNameStringW(cert, CERT_NAME_ATTR_TYPE, 0, oid, to, n);
    };

    return text(get);
}

std::string Names::whole(PCCERT_CONTEXT cert)
{
    const auto get = [&](wchar_t* to, DWORD n)
    {
        return CertNameToStrW(X509_ASN_ENCODING, &cert->pCertInfo->Subject,
                              CERT_X500_NAME_STR | CERT_NAME_STR_REVERSE_FLAG, to, n);
    };

    return text(get);
}

#endif

} // namespace updraft::agent
