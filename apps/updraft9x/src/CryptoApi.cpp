#include "CryptoApi.h"

#include "SystemDll.h"

#include <cpuid.h>
#include <windows.h>
#include <wincrypt.h>

namespace updraft::win9x
{

bool CryptoApi::fill(void* to, DWORD size)
{
    decltype(::CryptAcquireContextA)* acquire = nullptr;
    decltype(::CryptGenRandom)* random = nullptr;
    decltype(::CryptReleaseContext)* release = nullptr;

    if (!SystemDll::find(acquire, "advapi32.dll", "CryptAcquireContextA") ||
        !SystemDll::find(random, "advapi32.dll", "CryptGenRandom") ||
        !SystemDll::find(release, "advapi32.dll", "CryptReleaseContext"))
    {
        return false;
    }

    HCRYPTPROV p = 0;

    if (!acquire(&p, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
    {
        return false;
    }

    const bool ok = random(p, size, static_cast<BYTE*>(to)) != 0;

    release(p, 0);
    return ok;
}

} // namespace updraft::win9x
