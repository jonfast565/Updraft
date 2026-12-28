// The Windows Credential Manager: a generic credential per name, for this user on this machine. Written, not verified.
#include "CredentialStore.h"

#include "updraft/base/Text.h"
#include "updraft/secret_store/SecretStore.h"

#include <windows.h>
#include <wincred.h>

namespace updraft::secret_store
{

CredentialStore::Answer CredentialStore::read(const std::string& name)
{
    PCREDENTIALW c = nullptr;

    if (!CredReadW(target(name).c_str(), CRED_TYPE_GENERIC, 0, &c))
    {
        return { std::nullopt, GetLastError() != ERROR_NOT_FOUND };
    }

    std::string out(reinterpret_cast<const char*>(c->CredentialBlob), c->CredentialBlobSize);

    CredFree(c);
    return { std::move(out) };
}

bool CredentialStore::keep(const std::string& name, const std::string& secret, const std::string& label)
{
    if (secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
    {
        return false;
    }

    const std::u16string shown = base::Text::toUtf16(label);
    std::wstring text = target(name);
    std::wstring user = L"session";
    std::wstring comment(shown.begin(), shown.end());
    std::string blob = secret;
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = text.data();
    c.UserName = user.data();
    c.Comment = comment.data();
    c.CredentialBlob = reinterpret_cast<LPBYTE>(blob.data());
    c.CredentialBlobSize = DWORD(blob.size());
    c.Persist = CRED_PERSIST_LOCAL_MACHINE; // not roamed

    return CredWriteW(&c, 0) != 0;
}

std::unique_ptr<SecretStore> SecretStore::native()
{
    return std::make_unique<CredentialStore>();
}

} // namespace updraft::secret_store
