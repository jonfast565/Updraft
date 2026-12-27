#include "ConsoleHost.h"

#include "updraft/base/ConsoleProgress.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>

using namespace updraft;

void ConsoleHost::detail(const std::string& line)
{
    std::cout.flush();

    if (bar.mode() == base::ConsoleProgress::Mode::Redraw)
    {
        bar.note(line);
    }
    else
    {
        std::cout << line << "\n" << std::flush;
    }
}

void ConsoleHost::progress(int i, int n, const std::string& d)
{
    if (std::getenv("UPDRAFTCTL_PROGRESS"))
    {
        std::cout << "[" << i + 1 << "/" << n << "] " << d << "\n"; // older scripts
    }

    p.op(i, n, d);
    show();
}
