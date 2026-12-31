#include "ScmProcessHost.h"

#include "ServiceWin.h"

#include <iostream>
#include <string>

using namespace updraft;

int ScmProcessHost::run(io::EventLoop& loop, const Serve& serve, bool asService)
{
    if (!asService)
    {
        return serve();
    }

    std::string why;

    const auto stop = [&loop]
    {
        loop.stop();
    };

    if (!ServiceWin::begin(stop, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    const int code = serve();

    ServiceWin::end(code);
    return code;
}
