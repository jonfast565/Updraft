// +--------------------------------------------------------------------------------------------------+
// | File:        AdminSession.h                                                                      |
// | Description: TestAdmin's session as a fleet client knows it.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "KnownAdmin.h"
#include "updraft/fleet_client/Session.h"

namespace updraft::test
{

// TestAdmin's session as a fleet client knows it.
class AdminSession
{
public:
    static fleet_client::Session get()
    {
        fleet_client::Session session;
        session.token = KnownAdmin::kToken;
        session.user = KnownAdmin::kName;
        session.role = "admin";
        session.method = "password";

        return session;
    }
};

} // namespace updraft::test
