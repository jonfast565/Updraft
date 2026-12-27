#include "TrustFileMachine.h"

bool TrustFileMachine::init()
{
    if (!f.init())
    {
        return false;
    }

    cfg = f.config();

    std::string why;
    for (const char* v : { "1.0.0", "2.0.0", "3.0.0" })
    {
        packages[v] = f.makePackage(v, { { "app.txt", v } }, &why);
        REQUIRE_MESSAGE(why.empty(), why);
    }

    for (int i = 0; i < 3; ++i)
    {
        later.push_back(test::Operator::everything());
    }

    return true;
}
