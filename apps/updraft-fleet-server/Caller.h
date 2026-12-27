// +--------------------------------------------------------------------------------------------------+
// | File:        Caller.h                                                                            |
// | Description: Who is making a request.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/Account.h"
#include "updraft/accounts/KeyScope.h"
#include "updraft/accounts/Roles.h"
#include "updraft/accounts/Session.h"

#include <string>

// Who is making a request.
struct Caller
{
    enum class Kind
    {
        Nobody,
        SharedToken,
        Person,
        Lapsed,
        Program
    }; // Lapsed: a company sign-in the provider must confirm again. Program: with a person's access key or connected by them, at /mcp only
    Kind kind = Kind::Nobody;
    updraft::accounts::Account account; // Person, Lapsed and Program: whose key it is
    updraft::accounts::Session session;
    updraft::accounts::AccessKey key; // Program
    bool client = false;              // Program: connected on the sign-in page (ClientGrants.h), not with an access key
    std::string owes;                 // "password" or "two-factor": what must be settled before anything else

    updraft::accounts::Role role() const
    {
        return kind == Kind::SharedToken ? updraft::accounts::Role::Admin : account.role;
    }

    // Whether they may read what is for operators: script texts, output.
    bool readsScripts() const
    {
        return updraft::accounts::Roles::covers(role(), updraft::accounts::Role::Operator) &&
               (kind != Kind::Program || key.may(updraft::accounts::KeyScope::Private));
    }

    // How an action is attributed: the user name, "alex via key laptop", "alex via client Claude Code (claude.ai)", or
    // "shared admin token".
    std::string label() const
    {
        return kind == Kind::SharedToken ? "shared admin token"
               : kind == Kind::Program   ? account.name + (client ? " via client " : " via key ") + key.name
                                         : account.name;
    }
};
