// +--------------------------------------------------------------------------------------------------+
// | File:        Trust.h                                                                             |
// | Description: Windows 2000 and later: the calls that check a file's code signature and name who   |
// |              it is from.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtFeatures.h"
#include "NtSystem.h"

#include <cstdio>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

namespace updraft::win9x
{

struct Trust
{
    static const Trust* get()
    {
        static Trust trust;
        static const bool there = UPDRAFT_NT_SIGNERS && NtSystem::version() >= 5 && trust.load();

        return there ? &trust : nullptr;
    }

    decltype(::WinVerifyTrust)* verify = nullptr;
    decltype(::WTHelperProvDataFromStateData)* data = nullptr;
    decltype(::WTHelperGetProvSignerFromChain)* signer = nullptr;
    decltype(::WTHelperGetProvCertFromChain)* certificate = nullptr;
    decltype(::CertGetNameStringA)* name = nullptr;
    decltype(::CertNameToStrA)* whole = nullptr;

private:
    bool load();
};

} // namespace updraft::win9x
