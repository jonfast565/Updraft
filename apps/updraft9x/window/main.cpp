// Updraft.exe: the window for Windows 95 to 7. updraft9x.exe beside it does the work.
#include "MainWindow.h"

int WINAPI WinMain(HINSTANCE program, HINSTANCE, LPSTR, int show) { return updraft::win9x::MainWindow::run(program, show); }
