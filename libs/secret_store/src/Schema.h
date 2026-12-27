// +--------------------------------------------------------------------------------------------------+
// | File:        Schema.h                                                                            |
// | Description: libsecret-1's stable C interface, as in secret-schema.h and secret-password.h.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <dlfcn.h>

namespace updraft::secret_store
{

// libsecret-1's stable C interface, as in secret-schema.h and secret-password.h.
struct Schema
{
    const char* name;
    int flags;

    struct
    {
        const char* name;
        int type;
    } attributes[32];

    int reserved;
    void *reserved1, *reserved2, *reserved3, *reserved4, *reserved5, *reserved6, *reserved7;
};

} // namespace updraft::secret_store
