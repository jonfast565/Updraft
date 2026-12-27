// +--------------------------------------------------------------------------------------------------+
// | File:        LastingStore.h                                                                      |
// | Description: A key store that says it lasts, as the system's does.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/MemoryStore.h"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::test
{

// A key store that says it lasts, as the system's does.
class LastingStore : public secret_store::MemoryStore
{
public:
    bool persistent() const override { return true; }

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override
    {
        return !full && MemoryStore::keep(name, secret, label);
    }

    bool full = false;
};

} // namespace updraft::test
