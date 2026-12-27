// +--------------------------------------------------------------------------------------------------+
// | File:        Classic.h                                                                           |
// | Description: The window's controls for a Mac without the Appearance Manager (System 6 to 7.6,    |
// |              and every 68K program): plain black and white, as programs looked then.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ButtonLook.h"
#include "FontStyle.h"
#include "Platinum.h"

#include <string>
#include <vector>

namespace updraft::macos9
{

using platinum::ButtonLook;
using platinum::FontStyle;

// The window's controls for a Mac without the Appearance Manager (System 6 to 7.6, and every 68K program): plain black
// and white, as programs looked then. Buttons and scroll bars are the system's; tabs, groups, texts and progress bars
// are drawn here, as controls of our own kind ('CDEF' 128 in updraft.r leads to `define`).
class Classic
{
public:
    static long RegisterAppearanceClient();
    static OSErr GetDialogItemAsControl(DialogPtr dialog, short item, ControlHandle* control);
    static long SetThemeWindowBackground(WindowPtr window, short brush, Boolean update);
    static long DrawThemeListBoxFrame(const Rect* box, unsigned long state);
    static long DrawThemeButton(const Rect* box, unsigned short kind, const ButtonLook* look, const ButtonLook* before,
                                UniversalProcPtr erase, UniversalProcPtr label, unsigned long data);
    static long UseThemeFont(unsigned short font, short script);
    static OSErr StandardAlert(short kind, const unsigned char* error, const unsigned char* explanation,
                               const void* options, short* hit);
    static OSErr CreateRootControl(WindowPtr window, ControlHandle* root);
    static OSErr EmbedControl(ControlHandle control, ControlHandle inside);
    static OSErr ActivateControl(ControlHandle control);
    static OSErr DeactivateControl(ControlHandle control);
    static OSErr SetControlVisibility(ControlHandle control, Boolean visible, Boolean draw);
    static OSErr SetControlFontStyle(ControlHandle control, const FontStyle* style);
    static OSErr SetControlData(ControlHandle control, short part, OSType what, long size, const void* data);
    static ControlHandle FindControlUnderMouse(Point where, WindowPtr window, short* part);
    static short HandleControlClick(ControlHandle control, Point where, short modifiers, ControlActionUPP action);
    static OSErr IdleControls(WindowPtr window);
    static ControlHandle make(WindowPtr window, const Rect& place, const unsigned char* title, short value, short most,
                              short kind, long reference);
    static void forget(WindowPtr window); // before it is disposed of
    static void drawOver();               // after the window's controls: the ring around the main button

private:
    struct Part
    {
        ControlHandle control;
        short kind = 0;
        ControlHandle inside = nullptr;
        bool shown = true;
        bool enabled = true;
        bool small = false;
        bool ring = false;
        bool unknown = false;
        std::string text;
        std::vector<std::string> tabs;
    };

    enum : short
    {
        kOwnKind = 128 * 16
    };

    static short width(const std::string& text);

    static Part* find(ControlHandle control);
    static void apply(const Part& part); // what the system is told of being shown and enabled
    static bool visible(const Part& part);

    static pascal long define(short variant, ControlHandle control, short message, long parameter)
    {
        return answer(variant, control, message, parameter);
    }

    static long answer(short variant, ControlHandle control, short message, long parameter);
    static void draw(const Part& part, short kind);
    static void drawTabs(const Part& part, const Rect& all);
    static void drawText(const std::string& text, const Rect& in, bool small);
    static void drawRing(const Part& part);
    static short height(const unsigned char* text, const Rect& at);
    static void fit(DialogPtr dialog, const unsigned char* title, const unsigned char* text);
    static void drawWithRing(DialogPtr dialog, short button); // around the button that Return presses
    static void drawPopUp(const Rect& box, bool can);
    static short tabAt(const Part& part, Point at);
    static void leadToDefine();

    static inline std::vector<Part> s_parts;
    static inline bool s_active = true;
    static inline short s_phase = 0; // of a progress bar that does not know how far it is
};

} // namespace updraft::macos9
