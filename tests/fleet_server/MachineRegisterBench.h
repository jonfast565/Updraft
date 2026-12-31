// +--------------------------------------------------------------------------------------------------+
// | File:        MachineRegisterBench.h                                                              |
// | Description: A server with accounts on which machines join with codes and then send requests     |
// |              proven by their own keys.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../accounts/AccountsServer.h"
#include "Hand.h"

using namespace updraft;

struct MachineRegisterBench
{
    static constexpr std::chrono::hours kDay{ 24 };

    test::AccountsServer s;
    base::Crypto::KeyPair maker = base::Crypto::generateKeyPair(); // the personal key of whoever makes the codes

    std::string admin;

    MachineRegisterBench()
    {
        s.start();
        s.add("root-admin", accounts::Role::Admin);
        admin = s.token("root-admin");
    }

    template <class F>
    auto reg(F f)
    {
        decltype(f(std::declval<MachineRegister&>())) r{};

        const auto useRegister = [&]
        {
            r = f(test::TestMachines::registerOf(s.server()));
        };

        s.server().exclusively(useRegister);
        return r;
    }

    EnrollCode code(int uses = 1, const std::string& only = {}, std::chrono::hours lasts = kDay);

    test::AccountsServer::Answer post(const std::string& path, const std::string& body,
                                      const std::string& authorization);

    test::AccountsServer::Answer join(Hand* m, const EnrollCode& c);

    Hand joined(const std::string& machine);

    test::AccountsServer::Answer send(Hand* m, const std::string& path, const base::Json& body)
    {
        const std::string text = body.dump();

        return post(path, text, m->header(path, text));
    }

    base::Json listed(const std::string& machine);

    test::AccountsServer::Answer access(const std::string& machine, const char* what)
    {
        return s.call("POST", "/admin/machines/" + machine + "/access", admin, base::Json().set("access", what));
    }
};
