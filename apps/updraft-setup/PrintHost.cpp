#include "PrintHost.h"

#include "updraft/setup/LoggingHost.h"

#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#endif
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QApplication>
#include <QtQml/qqmlregistration.h>
#endif

using namespace updraft;
using namespace updraft::setup;

void PrintHost::progress(int i, int n, const std::string& d)
{
    if (verbose)
    {
        if (const std::string stepLine = LoggingHost::stepLine(i, n, d); !stepLine.empty())
        {
            bar.note(redact(stepLine));
        }
    }

    p.op(i, n, d);
    show();
}
