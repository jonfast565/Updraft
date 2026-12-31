// +--------------------------------------------------------------------------------------------------+
// | File:        EventLog.h                                                                          |
// | Description: Sign-ins, failures and account changes on standard error, one line each, from the   |
// |              server and from the local command.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccountEvent.h"

#include <iostream>

// Sign-ins, failures and account changes on standard error, one line each, from the server and from the local command.
// No secret is ever in an event.
class EventLog
{
public:
    static void write(const updraft::accounts::AccountEvent& e)
    {
        std::cerr << updraft::base::Time::toIso(e.when) << " " << e.kind << (e.actor.empty() ? "" : " by " + e.actor)
                  << (e.subject.empty() ? "" : " account " + e.subject)
                  << (e.address.empty() ? "" : " from " + e.address) << (e.detail.empty() ? "" : ": " + e.detail)
                  << std::endl;
    }
};
