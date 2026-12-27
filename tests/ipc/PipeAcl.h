// +--------------------------------------------------------------------------------------------------+
// | File:        PipeAcl.h                                                                           |
// | Description: A pipe's access list in SDDL form, read through a client handle; "" when it cannot  |
// |              be read.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RawSocket.h"

#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <string>
#ifdef _WIN32
#include <cstdlib>
#endif

using namespace updraft;
using namespace std::chrono_literals;

namespace updraft::test::ipc_cases
{

#ifdef _WIN32
// A pipe's access list in SDDL form, read through a client handle; "" when it cannot be read.
class PipeAcl
{
public:
    static std::string of(const std::string& path)
    {
        const RawSocket socket(path, READ_CONTROL | GENERIC_READ);
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;

        if (!socket.ok() || GetSecurityInfo(socket.handle(), SE_KERNEL_OBJECT,
                                            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                                            nullptr, &dacl, nullptr, &sd) != ERROR_SUCCESS)
        {
            return {};
        }

        LPSTR text = nullptr;
        std::string out;

        if (ConvertSecurityDescriptorToStringSecurityDescriptorA(sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &text,
                                                                 nullptr))
        {
            out = text;
        }

        LocalFree(text);
        LocalFree(sd);
        return out;
    }
};

#endif

} // namespace updraft::test::ipc_cases

using namespace updraft::test::ipc_cases;
