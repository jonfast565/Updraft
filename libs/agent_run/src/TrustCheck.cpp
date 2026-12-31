#include "TrustCheck.h"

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
TrustCheck::TrustCheck(const std::wstring& path)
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

#endif

} // namespace updraft::agent
