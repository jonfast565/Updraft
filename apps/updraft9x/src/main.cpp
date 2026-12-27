// updraft9x.exe (Windows 3.1 to Me) and updraftnt.exe (NT 3.1 to 8.1): the verbs of legacy::Cli. The window
// (Updraft.exe) starts it and reads status.ini; a person can use it from a DOS prompt too. Settings, records and
// private copies are in its folder.
#include "MainClient.h"
#include "NoRandom.h"
#include "NtService.h"
#include "TakeOver.h"
#include "Win9xHost.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Files.h"

#include <cstdio>
#include <windows.h>

using namespace updraft;

int main(int argc, char** argv)
{
    legacy::NoRandom::install();
    SetErrorMode(SEM_FAILCRITICALERRORS); // no CD in the drive is an answer, not a message box
    return MainClient::start(MainClient::Words(argv + 1, argv + argc));
}
