// The std suites' main: doctest's runner, then each suite's teardown.
#include "Main.h"

int main(int argc, char** argv)
{
    return updraft::test::Main::run(argc, argv);
}
