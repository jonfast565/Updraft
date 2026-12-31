// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxAccounts.h                                                                     |
// | Description: Linux by its files, "" or a fake tree, and by the usual tools.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/machine_care/AccountSystem.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/SudoRules.h"
#include "updraft/model/AccountReport.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Linux by its files, "" or a fake tree, and by the usual tools.
class UPDRAFT_MACHINE_CARE_EXPORT LinuxAccounts : public AccountSystem
{
public:
    LinuxAccounts(std::string root, Exec exec, unsigned ownUid, base::TimePoint now = base::Time::now())
        : m_root(std::move(root)),
          m_exec(std::move(exec)),
          m_own(ownUid),
          m_now(now)
    {}

    AccountReport read() override;
    std::string apply(const Change& c) override;
    std::string takeBack(const std::string& name) override;

private:
    struct User
    {
        std::string name;
        std::string password;
        std::string home;
        std::string shell;
        unsigned uid = 0;
        unsigned gid = 0;
    };

    struct Group
    {
        std::string name;
        unsigned gid = 0;
        std::vector<std::string> members;
    };

    static std::vector<std::vector<std::string>> table(const std::string& path, std::size_t columns);
    static bool customary(const std::string& group);

    std::vector<User> users() const;
    std::vector<Group> groupsOf(const User& u) const; // those it is in
    std::vector<Group> groups() const;
    Is enabled(const User& user) const;
    bool hasKeys(const User& user) const; // for SSH
    Is admin(const User& u, const SudoRules& rules) const;
    std::string last(unsigned uid) const;
    std::string makeAdmin(const std::string& name) const;
    std::string takeAdmin(const std::string& name) const;
    std::string run(const std::string& tool, const std::vector<std::string>& args) const;
    std::string m_root;
    Exec m_exec;
    unsigned m_own;
    base::TimePoint m_now;
};

} // namespace updraft::agent
