// +--------------------------------------------------------------------------------------------------+
// | File:        Platinum.h                                                                          |
// | Description: On a classic Mac, the Appearance Manager's calls and constants, looked up while the |
// |              program runs.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertButtons.h"
#include "ButtonLook.h"
#include "FontStyle.h"

#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

namespace updraft::macos9::platinum
{

// The parts of the Appearance Manager this program uses, looked up while it runs: it came with Mac OS 8, and 68K
// programs do without. Retro68 has no header for them; the names and numbers are those of Apple's Appearance.h,
// ControlDefinitions.h and Dialogs.h.

// Kinds of controls, for NewControl
enum : short
{
    kProgressBar = 80,
    kLargeTabs = 128,
    kTitledGroupBox = 160,
    kStaticText = 288,
    kPushButton = 368,
    kCheckBox = 369,
    kLiveScrollBar = 386
};

enum : short
{
    kWholeControl = 0,
    kButtonPart = 10,
    kUpPart = 20,
    kDownPart = 21,
    kPageUpPart = 22,
    kPageDownPart = 23
};

// What SetControlData sets
enum : OSType
{
    kFontTag = 'font',
    kTextTag = 'text',
    kDefaultTag = 'dflt',
    kIndeterminateTag = 'inde',
    kTabTag = 'tabi',
    kTabRectTag = 'rect'
};

enum : short
{
    kUseFont = 1,
    kSmallSystemFont = -2
};

enum : unsigned long
{
    kInactive = 0,
    kActive = 1
};

enum : unsigned short
{
    kPopUpButton = 5,
    kBevelButton = 8
};

enum : short
{
    kDialogBackground = 1,
    kInactiveDialogBackground = 2
};

enum : unsigned short
{
    kSmallFont = 1,
    kViewsFont = 3
};

enum : short
{
    kSystemScript = -1
};

enum : short
{
    kStopAlert = 0,
    kNoteAlert = 1,
    kCautionAlert = 2
};

static_assert(sizeof(AlertButtons) == 24);
// Each is the system's where there is an Appearance Manager to find, else this program's own plain version of it
// (Classic).
bool appearance();

ControlHandle control(WindowPtr window, const Rect& place, const unsigned char* title, short value, short most,
                      short kind, long reference);

void forget(WindowPtr window); // before it is disposed of
void drawOver();               // after the window's controls
long RegisterAppearanceClient();
OSErr GetDialogItemAsControl(DialogPtr dialog, short item, ControlHandle* control);
long SetThemeWindowBackground(WindowPtr window, short brush, Boolean update);
long DrawThemeListBoxFrame(const Rect* box, unsigned long state);
long DrawThemeButton(const Rect* box, unsigned short kind, const ButtonLook* look, const ButtonLook* before,
                     UniversalProcPtr erase, UniversalProcPtr label, unsigned long data);

long UseThemeFont(unsigned short font, short script);
OSErr StandardAlert(short kind, const unsigned char* error, const unsigned char* explanation, const void* options,
                    short* hit);

OSErr CreateRootControl(WindowPtr window, ControlHandle* root);
OSErr EmbedControl(ControlHandle control, ControlHandle inside);
OSErr ActivateControl(ControlHandle control);
OSErr DeactivateControl(ControlHandle control);
OSErr SetControlVisibility(ControlHandle control, Boolean visible, Boolean draw);
OSErr SetControlFontStyle(ControlHandle control, const FontStyle* style);
OSErr SetControlData(ControlHandle control, short part, OSType what, long size, const void* data);
ControlHandle FindControlUnderMouse(Point where, WindowPtr window, short* part);
short HandleControlClick(ControlHandle control, Point where, short modifiers, ControlActionUPP action);
OSErr IdleControls(WindowPtr window);

} // namespace updraft::macos9::platinum
