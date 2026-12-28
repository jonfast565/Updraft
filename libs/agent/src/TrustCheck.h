// +--------------------------------------------------------------------------------------------------+
// | File:        TrustCheck.h                                                                        |
// | Description: One WinVerifyTrust call and the state it keeps, closed with this object.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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
// One WinVerifyTrust call and the state it keeps, closed with this object.
class TrustCheck
{
public:
    explicit TrustCheck(const std::wstring& path);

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

#endif

} // namespace updraft::agent
