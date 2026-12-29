// +--------------------------------------------------------------------------------------------------+
// | File:        TestAdmin.h                                                                         |
// | Description: An admin who is signed in to a fleet server that a suite runs in process, with a    |
// |              token the suite knows.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CtlSession.h"
#include "FleetServer.h"
#include "KnownAdmin.h"
#include "Test.h"
#include "updraft/accounts/AccountStore.h"

#include <cstdint>
#include <string>

namespace updraft::test
{

// An admin who is signed in to a fleet server that a suite runs in process, with a token the suite knows. The session
// outlasts every clock a suite makes up. There is no second factor, so what makes the server sign is refused.
class TestAdmin : public KnownAdmin
{
public:
    // After start(). A server on a database that had one keeps it.
    static void of(FleetServer& server)
    {
        const auto signIn = [&server]
        {
            const accounts::AccountStore& store = server.accounts().store();

            if (!store.sessionByToken(kToken))
            {
                store.addSession(session(account(store)), kToken);
            }

            REQUIRE(store.sessionByToken(kToken));
        };

        server.exclusively(signIn);
        CtlSession::use(kToken);
    }

private:
    static constexpr std::int64_t kFarAway = 7258118400; // the year 2200

    static std::string account(const accounts::AccountStore& store)
    {
        accounts::Account admin;
        admin.id = accounts::AccountStore::newId();
        admin.name = kName;
        admin.role = accounts::Role::Admin;
        admin.password = "no password has this hash";

        return store.add(admin) ? admin.id : store.byName(kName).value().id;
    }

    static accounts::Session session(const std::string& account)
    {
        accounts::Session session;
        session.account = account;
        session.method = "password";
        session.client = "tests";
        session.lastUsed = kFarAway;
        session.expires = kFarAway;

        return session;
    }
};

} // namespace updraft::test
