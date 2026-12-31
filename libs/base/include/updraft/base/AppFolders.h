// +--------------------------------------------------------------------------------------------------+
// | File:        AppFolders.h                                                                        |
// | Description: Where one operating system wants a program's files: a class for each system.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/Os.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft::base
{

// Where one operating system wants a program's files: a class for each system. They only put text together from what
// they are told of the account, so all of them are tested everywhere.
class UPDRAFT_BASE_EXPORT AppFolders
{
public:
    struct Account
    {
        std::function<std::string(const std::string& name)> variable; // of the environment, "" when it isn't set
        std::string home;                                             // what the account's record says
        std::int64_t user = -1;
        std::function<bool(const std::string& path)> isFolder;
    };

    explicit AppFolders(Account account);
    AppFolders(const AppFolders&) = delete;
    AppFolders& operator=(const AppFolders&) = delete;
    virtual ~AppFolders();

    static std::unique_ptr<AppFolders> forSystem(Os os, Account account);
    static std::unique_ptr<AppFolders> here(); // as this process sees them now

    virtual std::string systemState() const = 0;
    virtual std::string userData() const = 0;  // without the program's name
    virtual std::string userCache() const = 0; // the same
    virtual std::string systemSocket() const = 0;

    virtual std::string userSocket() const { return userState() + "/updraft.sock"; }

    virtual std::string systemCache() const { return systemState() + "/cache"; }

    virtual std::string systemLogs() const { return systemState() + "/logs"; }

    virtual std::string systemConfig() const { return systemState() + "/agent.json"; }

    virtual std::string userConfig() const { return userState() + "/agent.json"; }

    std::string userState() const { return userData() + "/" + kProgram; }

protected:
    static constexpr const char* kProgram = "Updraft";

    std::string variable(const std::string& name, const std::string& fallback = {}) const;
    std::string home() const; // $HOME first, as QDir::homePath did, then the account's record

    const Account& account() const { return m_account; }

private:
    Account m_account;
};

} // namespace updraft::base
