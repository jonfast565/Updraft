// The Wayland backend, driven line by line from stdin by check.py: each line is a command, each answer one line of
// "ok ..." or "no <reason>". For the test containers only (README.md); nothing here answers a portal's dialog.
#include "Harness.h"
#include "updraft/desk/Backends.h"
#ifdef KWIN_INPUT
#include "KwinInput.h"
#endif

#include <cstdio>
#include <iostream>

using namespace updraft::desk;

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
#ifdef KWIN_INPUT
    Harness h(std::make_unique<KwinInput>());
#else
    // --unattended: the kernel's own picture and input, as root (tests/desk/unattended)
    const std::string first = argc > 1 ? argv[1] : "/tmp/desk-state";
    Harness harness(first == "--unattended" ? Backends::unattended() : Backends::make(first));
#endif

    for (std::string text; std::getline(std::cin, text);)
    {
        harness.line(text);
    }
}
