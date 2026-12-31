// +--------------------------------------------------------------------------------------------------+
// | File:        NoAccounts.h                                                                        |
// | Description: The account system of computers where local accounts are not managed: everything is |
// |              answered with unsupported.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/AccountSystem.h"

#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <utmpx.h>
#endif

namespace updraft::agent
{

#ifndef _WIN32
// The account system of computers where local accounts are not managed: everything is answered with unsupported. Haiku
// has one user, and others have tools of their own
class NoAccounts : public AccountSystem
{
public:
    AccountReport read() override
    {
        AccountReport report;
        report.reason = "unsupported";

        return report;
    }

    std::string apply(const Change&) override { return "unsupported"; }
};

#endif

} // namespace updraft::agent
