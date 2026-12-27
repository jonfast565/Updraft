// Local-time install schedules across daylight-saving changes. The zone is set before Qt starts, so this is its own
// program.
#include "support/Env.h"
#include "support/Main.h"

#include <ctime>

using namespace updraft;

int main(int argc, char** argv)
{
    ::updraft::test::Env::set("TZ", "Europe/Berlin");
    tzset();
    return ::updraft::test::Main::run(argc, argv);
}
