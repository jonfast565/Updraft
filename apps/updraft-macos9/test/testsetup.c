/* Stands in for a vendor's installer: shows a window for two seconds and leaves a file named "Installed by TestSetup" on
   the disk it runs from. */
#include <Files.h>
#include <Fonts.h>
#include <Quickdraw.h>
#include <TextUtils.h>
#include <Windows.h>

int main(void)
{
    const Rect where = { 120, 160, 200, 480 };
    EventRecord event;
    unsigned long end;
    WindowPtr window;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitCursor();
    window = NewWindow(0, &where, "\pTestSetup", true, noGrowDocProc, (WindowPtr)-1, false, 0);
    SetPort(window);
    MoveTo(20, 45);
    DrawString("\pInstalling...");
    HCreate(0, 0, "\p:::Installed by TestSetup", 'ttxt', 'TEXT'); /* from <disk>:<client's folder>:work */

    for (end = TickCount() + 120; TickCount() < end;)
    {
        WaitNextEvent(everyEvent, &event, 10, 0);
    }

    return 0;
}
