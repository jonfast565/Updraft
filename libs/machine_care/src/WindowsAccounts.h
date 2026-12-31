// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsAccounts.h                                                                   |
// | Description: Windows: reads and changes the computer's local accounts.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include "updraft/machine_care/AccountSystem.h"
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <lm.h>
#include <sddl.h>
#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <vector>
#endif

namespace updraft::agent
{

#ifdef _WIN32
class WindowsAccounts : public AccountSystem
{
public:
    AccountReport read() override;
    std::string apply(const Change& c) override;
};

#endif

} // namespace updraft::agent
