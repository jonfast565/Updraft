#include "Check.h"

#include "Trust.h"

#include <cstdio>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

namespace updraft::win9x
{

Check::Check(const Trust& t, const std::wstring& path)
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

} // namespace updraft::win9x
