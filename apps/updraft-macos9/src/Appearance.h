// +--------------------------------------------------------------------------------------------------+
// | File:        Appearance.h                                                                        |
// | Description: The system's own functions, all of them or none.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ButtonLook.h"
#include "Classic.h"
#include "FontStyle.h"
#include "Platinum.h"

#include <cstdio>
#include <Files.h>

namespace updraft::macos9::platinum
{

// The system's own functions, all of them or none.
struct Appearance
{
    pascal long (*RegisterAppearanceClient)() = nullptr;
    pascal OSErr (*GetDialogItemAsControl)(DialogPtr dialog, short item, ControlHandle* control) = nullptr;
    pascal long (*SetThemeWindowBackground)(WindowPtr window, short brush, Boolean update) = nullptr;
    pascal long (*DrawThemeListBoxFrame)(const Rect* box, unsigned long state) = nullptr;
    pascal long (*DrawThemeButton)(const Rect* box, unsigned short kind, const ButtonLook* look,
                                   const ButtonLook* before, UniversalProcPtr erase, UniversalProcPtr label,
                                   unsigned long data) = nullptr;
    pascal long (*UseThemeFont)(unsigned short font, short script) = nullptr;
    pascal OSErr (*StandardAlert)(short kind, const unsigned char* error, const unsigned char* explanation,
                                  const void* options, short* hit) = nullptr;
    pascal OSErr (*CreateRootControl)(WindowPtr window, ControlHandle* root) = nullptr;
    pascal OSErr (*EmbedControl)(ControlHandle control, ControlHandle inside) = nullptr;
    pascal OSErr (*ActivateControl)(ControlHandle control) = nullptr;
    pascal OSErr (*DeactivateControl)(ControlHandle control) = nullptr;
    pascal OSErr (*SetControlVisibility)(ControlHandle control, Boolean visible, Boolean draw) = nullptr;
    pascal OSErr (*SetControlFontStyle)(ControlHandle control, const FontStyle* style) = nullptr;
    pascal OSErr (*SetControlData)(ControlHandle control, short part, OSType what, long size,
                                   const void* data) = nullptr;
    pascal ControlHandle (*FindControlUnderMouse)(Point where, WindowPtr window, short* part) = nullptr;
    pascal short (*HandleControlClick)(ControlHandle control, Point where, short modifiers,
                                       ControlActionUPP action) = nullptr;
    pascal OSErr (*IdleControls)(WindowPtr window) = nullptr;
    bool there = false;

    Appearance();

    static const Appearance& get()
    {
        static const Appearance appearance;

        return appearance;
    }
};

} // namespace updraft::macos9::platinum
