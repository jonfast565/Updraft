#include "NtSigner.h"

#include "NtFeatures.h"
#include "NtSystem.h"
#include "SystemDll.h"

#include <cstdio>

#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

namespace updraft::win9x
{

namespace
{

struct Trust
{
    static const Trust* get()
    {
        static Trust t;
        static const bool there = UPDRAFT_NT_SIGNERS && NtSystem::version() >= 5 && t.load();
        return there ? &t : nullptr;
    }

    decltype(::WinVerifyTrust)* verify = nullptr;
    decltype(::WTHelperProvDataFromStateData)* data = nullptr;
    decltype(::WTHelperGetProvSignerFromChain)* signer = nullptr;
    decltype(::WTHelperGetProvCertFromChain)* certificate = nullptr;
    decltype(::CertGetNameStringA)* name = nullptr;
    decltype(::CertNameToStrA)* whole = nullptr;

private:
    bool load()
    {
        constexpr const char *kTrust = "wintrust.dll", *kCrypt = "crypt32.dll";
        return SystemDll::find(verify, kTrust, "WinVerifyTrust") &&
               SystemDll::find(data, kTrust, "WTHelperProvDataFromStateData") &&
               SystemDll::find(signer, kTrust, "WTHelperGetProvSignerFromChain") &&
               SystemDll::find(certificate, kTrust, "WTHelperGetProvCertFromChain") &&
               SystemDll::find(name, kCrypt, "CertGetNameStringA") && SystemDll::find(whole, kCrypt, "CertNameToStrA");
    }
};

// One check and the state Windows keeps for it.
class Check
{
public:
    Check(const Trust& t, const std::wstring& path)
        : m_t(t)
    {
        m_file.cbStruct = sizeof m_file;
        m_file.pcwszFilePath = path.c_str();
        m_data.cbStruct = sizeof m_data;
        m_data.dwUIChoice = WTD_UI_NONE;
        m_data.fdwRevocationChecks = WTD_REVOKE_WHOLECHAIN;
        m_data.dwUnionChoice = WTD_CHOICE_FILE;
        m_data.pFile = &m_file;
        m_data.dwStateAction = WTD_STATEACTION_VERIFY;
        m_data.dwProvFlags = WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT;
        m_result = t.verify(static_cast<HWND>(INVALID_HANDLE_VALUE), &m_policy, &m_data);
    }

    ~Check()
    {
        m_data.dwStateAction = WTD_STATEACTION_CLOSE;
        m_t.verify(static_cast<HWND>(INVALID_HANDLE_VALUE), &m_policy, &m_data);
    }

    Check(const Check&) = delete;
    Check& operator=(const Check&) = delete;

    LONG result() const { return m_result; }

    PCCERT_CONTEXT signer() const
    {
        CRYPT_PROVIDER_DATA* data = m_t.data(m_data.hWVTStateData);
        CRYPT_PROVIDER_SGNR* first = data ? m_t.signer(data, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* cert = first ? m_t.certificate(first, 0) : nullptr;
        return cert ? cert->pCert : nullptr;
    }

private:
    const Trust& m_t;
    GUID m_policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO m_file = {};
    WINTRUST_DATA m_data = {};
    LONG m_result = TRUST_E_FAIL;
};

} // namespace

bool NtSigner::there()
{
    return Trust::get() != nullptr;
}

std::string NtSigner::problem(const std::string& file, const std::string& subject)
{
    const Trust* t = Trust::get();

    if (!t)
    {
        return "Windows cannot check who signed it";
    }

    wchar_t path[MAX_PATH] = {};

    if (MultiByteToWideChar(CP_ACP, 0, file.c_str(), -1, path, MAX_PATH) == 0)
    {
        return "Windows cannot check who signed it";
    }

    const Check check(*t, path);

    if (check.result() != ERROR_SUCCESS)
    {
        char code[16];
        std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(check.result()));
        return check.result() == TRUST_E_NOSIGNATURE ? "The installer is not signed"
                                                     : std::string("Its signature is not good here (") + code + ")";
    }

    const PCCERT_CONTEXT cert = check.signer();
    char oid[] = szOID_COMMON_NAME, name[512] = {}, whole[1024] = {};

    if (cert)
    {
        t->name(cert, CERT_NAME_ATTR_TYPE, 0, oid, name, sizeof name);
    }

    if (cert)
    {
        t->whole(X509_ASN_ENCODING, &cert->pCertInfo->Subject, CERT_X500_NAME_STR | CERT_NAME_STR_REVERSE_FLAG, whole,
                 sizeof whole);
    }

    if (!subject.empty() && (subject == name || subject == whole))
    {
        return {};
    }

    return std::string("It is signed by ") + (name[0] ? name : "somebody unknown") + ", not by " + subject;
}

} // namespace updraft::win9x
