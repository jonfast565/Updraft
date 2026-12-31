#include "updraft/base/AppFolders.h"

#include "folders/HaikuFolders.h"
#include "folders/LinuxFolders.h"
#include "folders/MacFolders.h"
#include "folders/WindowsFolders.h"
#include "system/SystemCalls.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"

#include <filesystem>
#include <system_error>
#include <utility>

namespace updraft::base
{

AppFolders::AppFolders(Account account)
    : m_account(std::move(account))
{}

AppFolders::~AppFolders() = default;

std::unique_ptr<AppFolders> AppFolders::forSystem(Os os, Account account)
{
    switch (os)
    {
    case Os::Windows:
        return std::make_unique<WindowsFolders>(std::move(account));
    case Os::MacOS:
        return std::make_unique<MacFolders>(std::move(account));
    case Os::Haiku:
        return std::make_unique<HaikuFolders>(std::move(account));
    case Os::Linux:
    case Os::Unknown:
        break;
    }

    return std::make_unique<LinuxFolders>(std::move(account));
}

std::unique_ptr<AppFolders> AppFolders::here()
{
    const auto read = [](const std::string& name)
    {
        std::string value;

        return Platform::envVar(name, &value) ? value : std::string();
    };

    const auto isFolder = [](const std::string& path)
    {
        std::error_code ec;

        return std::filesystem::is_directory(Fs::path(path), ec);
    };

    const SystemCalls& system = SystemCalls::here();

    return forSystem(system.os(), { read, system.accountHome(), system.userId(), isFolder });
}

std::string AppFolders::variable(const std::string& name, const std::string& fallback) const
{
    const std::string value = m_account.variable(name);

    return value.empty() ? fallback : value;
}

std::string AppFolders::home() const
{
    return variable("HOME", m_account.home.empty() ? "/" : m_account.home);
}

} // namespace updraft::base
