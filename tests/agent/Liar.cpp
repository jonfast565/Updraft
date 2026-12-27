#include "Liar.h"

#include "support/Joined.h"

#include <string>

bool Liar::init()
{
    if (!server.start() || !prepare())
    {
        return false;
    }

    cfg.report.url = "http://127.0.0.1:" + std::to_string(server.port()) + "/v1/report";
    test::Joined::in(cfg.stateDir, me, key);
    return true;
}
