#include "Main.h"

#include "CrashTrace.h"
#include "Teardowns.h"

#include <cstdlib>

namespace updraft::test
{

int Main::run(int argc, char** argv)
{
    CrashTrace::install();

    doctest::Context context(argc, argv);
    const int result = context.run();

    Teardowns::run();
    return result;
}

} // namespace updraft::test
