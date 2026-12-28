// +--------------------------------------------------------------------------------------------------+
// | File:        Check.h                                                                             |
// | Description: One check and the state Windows keeps for it.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Trust.h"

#include <cstdio>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

namespace updraft::win9x
{

// One check and the state Windows keeps for it.
class Check
{
public:
    Check(const Trust& t, const std::wstring& path);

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

} // namespace updraft::win9x
