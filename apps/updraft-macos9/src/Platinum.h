#pragma once
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

// The parts of Mac OS 9's Appearance Manager this program uses. Retro68 can link them but has no header for them; the names
// and numbers are those of Apple's Appearance.h, ControlDefinitions.h and Dialogs.h.
namespace updraft::macos9::platinum {

// Kinds of controls, for NewControl
enum : short { kProgressBar = 80, kLargeTabs = 128, kTitledGroupBox = 160, kStaticText = 288, kPushButton = 368, kLiveScrollBar = 386 };
enum : short { kWholeControl = 0, kButtonPart = 10, kUpPart = 20, kDownPart = 21, kPageUpPart = 22, kPageDownPart = 23 };
// What SetControlData sets
enum : OSType { kFontTag = 'font', kTextTag = 'text', kDefaultTag = 'dflt', kIndeterminateTag = 'inde', kTabTag = 'tabi', kTabRectTag = 'rect' };

struct FontStyle { short flags, font, size, style, mode, just; RGBColor fore, back; };
enum : short { kUseFont = 1, kSmallSystemFont = -2 };
struct TabInfo { short version, icon; Str255 name; };

struct ButtonLook { unsigned long state; unsigned short value, adornment; };
enum : unsigned long { kInactive = 0, kActive = 1 };
enum : unsigned short { kBevelButton = 8 };
enum : short { kDialogBackground = 1, kInactiveDialogBackground = 2 };
enum : unsigned short { kSmallFont = 1, kViewsFont = 3 };
enum : short { kSystemScript = -1 };
enum : short { kStopAlert = 0, kNoteAlert = 1, kCautionAlert = 2 };
#pragma pack(push, 2)   // as 68K Macs lay it out
struct AlertButtons { Boolean movable, help; UniversalProcPtr filter; const unsigned char *yes, *no, *other; short standard, cancel; unsigned short position; };
#pragma pack(pop)
static_assert(sizeof(AlertButtons) == 24);

extern "C" {
pascal long RegisterAppearanceClient();
pascal OSErr GetDialogItemAsControl(DialogPtr dialog, short item, ControlHandle *control);
pascal long SetThemeWindowBackground(WindowPtr window, short brush, Boolean update);
pascal long DrawThemeListBoxFrame(const Rect *box, unsigned long state);
pascal long DrawThemeButton(const Rect *box, unsigned short kind, const ButtonLook *look, const ButtonLook *before, UniversalProcPtr erase,
                            UniversalProcPtr label, unsigned long data);
pascal long UseThemeFont(unsigned short font, short script);
pascal OSErr StandardAlert(short kind, const unsigned char *error, const unsigned char *explanation, const void *options, short *hit);

pascal OSErr CreateRootControl(WindowPtr window, ControlHandle *root);
pascal OSErr EmbedControl(ControlHandle control, ControlHandle inside);
pascal OSErr ActivateControl(ControlHandle control);
pascal OSErr DeactivateControl(ControlHandle control);
pascal OSErr SetControlVisibility(ControlHandle control, Boolean visible, Boolean draw);
pascal OSErr SetControlFontStyle(ControlHandle control, const FontStyle *style);
pascal OSErr SetControlData(ControlHandle control, short part, OSType what, long size, const void *data);
pascal ControlHandle FindControlUnderMouse(Point where, WindowPtr window, short *part);
pascal short HandleControlClick(ControlHandle control, Point where, short modifiers, ControlActionUPP action);
pascal OSErr IdleControls(WindowPtr window);
}

} // namespace updraft::macos9::platinum
