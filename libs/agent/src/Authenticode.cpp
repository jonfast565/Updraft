#include "Authenticode.h"

#ifdef _WIN32
#include "updraft/base/Fs.h"

#include <windows.h>

#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <cstdio>

namespace updraft::agent
{

namespace
{

// One WinVerifyTrust call and the state it keeps, closed with this object.
class TrustCheck
{
public:
    explicit TrustCheck(const std::wstring& path)
    {
        m_file.cbStruct = sizeof m_file;
        m_file.pcwszFilePath = path.c_str();
        m_data.cbStruct = sizeof m_data;
        m_data.dwUIChoice = WTD_UI_NONE;
        m_data.fdwRevocationChecks = WTD_REVOKE_WHOLECHAIN;
        m_data.dwUnionChoice = WTD_CHOICE_FILE;
        m_data.pFile = &m_file;
        m_data.dwStateAction = WTD_STATEACTION_VERIFY;
        m_data.dwProvFlags = WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT | WTD_DISABLE_MD2_MD4;
        m_result = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &m_policy, &m_data);
    }

    ~TrustCheck()
    {
        m_data.dwStateAction = WTD_STATEACTION_CLOSE;
        WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &m_policy, &m_data);
    }

    TrustCheck(const TrustCheck&) = delete;
    TrustCheck& operator=(const TrustCheck&) = delete;

    LONG result() const { return m_result; }

    PCCERT_CONTEXT signer() const
    {
        CRYPT_PROVIDER_DATA* data = WTHelperProvDataFromStateData(m_data.hWVTStateData);
        CRYPT_PROVIDER_SGNR* first = data ? WTHelperGetProvSignerFromChain(data, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* cert = first ? WTHelperGetProvCertFromChain(first, 0) : nullptr;
        return cert ? cert->pCert : nullptr;
    }

private:
    GUID m_policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO m_file{};
    WINTRUST_DATA m_data{};
    LONG m_result = TRUST_E_FAIL;
};

class Names
{
public:
    static std::string utf8(const std::wstring& w)
    {
        const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
        std::string out(std::size_t(std::max(n, 0)), '\0');

        if (n > 0)
        {
            WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
        }

        return out;
    }

    static std::string common(PCCERT_CONTEXT cert)
    {
        char oid[] = szOID_COMMON_NAME;
        return text(
            [&](wchar_t* to, DWORD n)
            {
                return CertGetNameStringW(cert, CERT_NAME_ATTR_TYPE, 0, oid, to, n);
            });
    }

    static std::string whole(PCCERT_CONTEXT cert)
    {
        return text(
            [&](wchar_t* to, DWORD n)
            {
                return CertNameToStrW(X509_ASN_ENCODING, &cert->pCertInfo->Subject,
                                      CERT_X500_NAME_STR | CERT_NAME_STR_REVERSE_FLAG, to, n);
            });
    }

private:
    template <class Get>
    static std::string text(Get get)
    {
        const DWORD n = get(nullptr, 0); // with the closing zero; 1 = no such name

        if (n <= 1)
        {
            return {};
        }

        std::wstring w(n, L'\0');
        get(w.data(), n);
        w.resize(n - 1);
        return utf8(w);
    }
};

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

} // namespace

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

} // namespace updraft::agent

#else

namespace updraft::agent
{

std::string Authenticode::check(const std::string&, const std::string&)
{
    return "Windows signatures can only be checked on Windows";
}

} // namespace updraft::agent

#endif
