#include "FileServiceSetup.h"

#include "HeldPackages.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/machine_care/ServiceManager.h"

#include <iostream>

using namespace updraft;
using namespace updraft::agent;

int FileServiceSetup::install(const std::string& configPath, Scope scope) const
{
    const auto manager = ServiceManager::here();

    ServiceSpec spec;
    spec.exePath = base::Process::executablePath();

    if (spec.exePath.empty())
    {
        std::cerr << "error: cannot tell where this program is\n";
        return 1;
    }

    spec.configPath = base::Fs::absolutePath(configPath);
    spec.scope = scope;
    spec.logPath = manager->log(scope);

    const std::string text = manager->definition(spec);

    if (text.empty())
    {
        std::cerr << "error: the service file cannot hold these paths (control characters or invalid UTF-8)\n";
        return 1;
    }

    return write(scope, manager->file(scope), text);
}

int FileServiceSetup::remove(const std::string& configPath, Scope scope) const
{
    const auto manager = ServiceManager::here();
    const std::string path = manager->file(scope);

    if (base::Fs::existsAny(path))
    {
        run(manager->stop(scope)); // it may not run
    }

    HeldPackages::letGo(configPath);

    if (!base::Fs::remove(path))
    {
        std::cerr << "error: cannot remove " << path << "\n";
        return 1;
    }

    std::cerr << "removed " << path << "\n";
    return 0;
}

int FileServiceSetup::start(const std::string& configPath, Scope scope) const
{
    if (const int code = install(configPath, scope); code != 0)
    {
        return code;
    }

    const auto manager = ServiceManager::here();
    if (run(manager->start(scope)) || run(manager->restart(scope))) // known to the system already: started again
    {
        return 0;
    }

    std::cerr << "The settings are in place, but the agent did not start.\n";
    return 1;
}

int FileServiceSetup::restart(Scope scope) const
{
    const auto manager = ServiceManager::here();
    if (base::Fs::existsAny(manager->file(scope)))
    {
        run(manager->restart(scope));
    }

    return 0;
}

bool FileServiceSetup::run(const std::vector<std::string>& command)
{
    return !command.empty() &&
           base::Process::run(command.front(), { command.begin() + 1, command.end() }).exitCode == 0;
}

int FileServiceSetup::write(Scope scope, const std::string& path, const std::string& text)
{
    std::string why;
    const std::string dir = base::Fs::utf8(base::Fs::path(path).parent_path());
    if (!base::Fs::makeDirs(dir, &why) || !base::Fs::writeFileAtomic(path, text, base::Fs::Access::KeepOrShared, &why))
    {
        std::cerr << "error: cannot write " << path << " (" << why << ")"
                  << (scope == Scope::System ? ": system services need root\n" : "\n");
        return 1;
    }

    std::cerr << "wrote " << path << "\n" << ServiceManager::here()->howToStart(scope) << "\n";
    return 0;
}
