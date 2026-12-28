// +--------------------------------------------------------------------------------------------------+
// | File:        CredentialStore.h                                                                   |
// | Description: Windows: keeps secrets in the Credential Manager.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/secret_store/SecretStore.h"

#include <windows.h>
#include <wincred.h>

namespace updraft::secret_store
{

class CredentialStore final : public SecretStore
{
public:
    Answer read(const std::string& name) override;

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override;

    bool remove(const std::string& name) override
    {
        return CredDeleteW(target(name).c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    }

    bool persistent() const override { return true; }

    std::string describe() const override { return "the Windows Credential Manager"; }

private:
    static std::wstring target(const std::string& name)
    {
        const std::u16string wide = base::Text::toUtf16("Updraft Fleet: " + name);

        return std::wstring(wide.begin(), wide.end());
    }
};

} // namespace updraft::secret_store
