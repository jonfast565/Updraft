// +--------------------------------------------------------------------------------------------------+
// | File:        FakeComputer.h                                                                      |
// | Description: A computer with made-up accounts, so that tests touch no real account.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A computer whose accounts are made up: nothing here touches an account of this one.
#include "updraft/machine_care/AccountSystem.h"

#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::agent
{

struct FakeComputer
{
    using Is = AccountReport::Is;
    using Fixed = AccountReport::Fixed;
    using Op = fleet::AccountChange::Op;
    std::mutex lock;
    std::map<std::string, AccountReport::Account> all;
    std::vector<std::string> did;
    std::string broken;         // what its tools answer
    std::function<void()> asks; // just before anything is changed

    FakeComputer()
    {
        put("root", Is::No, Is::Yes, Fixed::System);
        put("admin", Is::Yes, Is::Yes);
        put("anna", Is::Yes, Is::No);
        put("bob", Is::Yes, Is::No);
    }

    void put(const std::string& name, Is enabled, Is admin, Fixed fixed = Fixed::No)
    {
        const std::lock_guard guard(lock);

        all[name] =
        {
            name,
            enabled,
            admin,
            {},
            fixed
        };
    }

    Is admin(const std::string& name)
    {
        const std::lock_guard guard(lock);

        return all[name].admin;
    }

    class System : public AccountSystem
    {
    public:
        explicit System(FakeComputer& c)
            : m_c(c)
        {}

        AccountReport read() override
        {
            const std::lock_guard guard(m_c.lock);
            AccountReport report;

            for (const auto& [name, a] : m_c.all)
            {
                report.add(a);
            }

            return report;
        }

        std::string apply(const Change& c) override
        {
            if (m_c.asks)
            {
                m_c.asks();
            }

            const std::lock_guard guard(m_c.lock);

            m_c.did.push_back(fleet::AccountChange::opName(c.op) + ' ' + c.name);

            if (!m_c.broken.empty())
            {
                return m_c.broken;
            }

            auto& one = m_c.all[c.name];
            if (c.op == Op::Admin || c.op == Op::NoAdmin)
            {
                one.admin = c.op == Op::Admin ? Is::Yes : Is::No;
            }
            else
            {
                one.enabled = c.op == Op::Lock ? Is::No : Is::Yes;
            }

            return {};
        }

    private:
        FakeComputer& m_c;
    };
};

} // namespace updraft::agent
