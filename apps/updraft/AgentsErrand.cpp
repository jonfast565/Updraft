#include "AgentsErrand.h"

#ifdef __APPLE__
#include "updraft/desk_helper/HelperMain.h"
#endif

#include <string_view>
#ifdef __APPLE__
#include <QtQml/qqmlregistration.h>
#include <dlfcn.h>
#endif

using namespace updraft;
#ifdef __APPLE__
int AgentsErrand::run(int argc, char** argv)
{
    if (std::string_view(argv[1]) == "--unattended")
    {
        return desk_helper::HelperMain::run({ argv + 2, argv + argc });
    }

    void* login = ::dlopen("/System/Library/PrivateFrameworks/login.framework/Versions/Current/login", RTLD_LAZY);
    const auto lock = login ? reinterpret_cast<int (*)()>(::dlsym(login, "SACLockScreenImmediate")) : nullptr;
    return lock ? lock() : 1;
}

#endif
