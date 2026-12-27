// Updraft.exe: the window. updraft9x.exe or updraftnt.exe beside it does the work. "Updraft.exe /tray", as from the
// StartUp folder, shows only the icon beside the clock.
#include "MainWindow.h"
#include "NoRandom.h"

#include <string_view>

int WINAPI WinMain(HINSTANCE program, HINSTANCE, LPSTR line, int show)
{
    updraft::legacy::NoRandom::install(); // before the first check sum
    return updraft::win9x::MainWindow::run(program, show,
                                           std::string_view(line).find("/tray") != std::string_view::npos);
}
