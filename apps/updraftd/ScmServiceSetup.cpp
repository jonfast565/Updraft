#include "ScmServiceSetup.h"

#include "ServiceWin.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include <iostream>

using namespace updraft;
using namespace updraft::agent;

int ScmServiceSetup::install(const std::string& configPath, Scope scope) const
{
    if (!wholeMachine(scope))
    {
        return 3;
    }

    std::string err;
    if (!ServiceWin::install(base::Process::executablePath(), base::Fs::absolutePath(configPath), &err))
    {
        std::cerr << "error: " << err << "\n";
        return 1;
    }

    std::cerr << "installed and started the UpdraftAgent service\n";
    return 0;
}

int ScmServiceSetup::remove(const std::string&, Scope scope) const
{
    if (!wholeMachine(scope))
    {
        return 3;
    }

    std::string err;
    if (!ServiceWin::uninstall(&err))
    {
        std::cerr << "error: " << err << "\n";
        return 1;
    }

    std::cerr << "removed the UpdraftAgent service\n";
    return 0;
}

int ScmServiceSetup::start(const std::string& configPath, Scope scope) const
{
    return install(configPath, scope); // that starts it
}

int ScmServiceSetup::restart(Scope) const
{
    return 0; // the installer did: ServiceWin::install starts one that is there again
}

bool ScmServiceSetup::wholeMachine(Scope scope)
{
    if (scope == Scope::User)
    {
        std::cerr << "error: a Windows service is machine-wide; leave out --user\n";
    }

    return scope != Scope::User;
}
