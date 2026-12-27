// base::LocalTime across daylight-saving changes. The zone is set before anything reads it, so this is its own program.
#include "support/Env.h"
#include "support/Main.h"

#include <chrono>
#include <cstdlib>
#include <ctime>

using namespace std::chrono;

int main(int argc, char** argv)
{
    ::updraft::test::Env::set("TZ", "Europe/Berlin");
#ifdef _WIN32
    _tzset();
#else
    tzset();
#endif
    return ::updraft::test::Main::run(argc, argv);
}
