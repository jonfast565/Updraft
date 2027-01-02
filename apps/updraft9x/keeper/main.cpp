// updkeep.exe, and updkeep3.exe on Windows 3.1: opens Updraft again when it is gone. Updraft starts it.
#include "KeeperWindow.h"
#include "NoRandom.h"

int WINAPI WinMain(HINSTANCE program, HINSTANCE, LPSTR, int)
{
    updraft::legacy::NoRandom::install();
    return updraft::win9x::KeeperWindow::run(program);
}
