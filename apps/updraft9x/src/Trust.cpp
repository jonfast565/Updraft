#include "Trust.h"

#include "SystemDll.h"

#include <cstdio>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

namespace updraft::win9x
{

bool Trust::load()
{
    constexpr const char* kTrust = "wintrust.dll";
    constexpr const char* kCrypt = "crypt32.dll";

    return SystemDll::find(verify, kTrust, "WinVerifyTrust") &&
           SystemDll::find(data, kTrust, "WTHelperProvDataFromStateData") &&
           SystemDll::find(signer, kTrust, "WTHelperGetProvSignerFromChain") &&
           SystemDll::find(certificate, kTrust, "WTHelperGetProvCertFromChain") &&
           SystemDll::find(name, kCrypt, "CertGetNameStringA") && SystemDll::find(whole, kCrypt, "CertNameToStrA");
}

} // namespace updraft::win9x
