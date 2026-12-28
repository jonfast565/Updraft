#include "Platinum.h"

#include "Appearance.h"
#include "ButtonLook.h"
#include "Classic.h"
#include "FontStyle.h"
#include "SharedLibrary.h"

namespace updraft::macos9::platinum
{

bool appearance()
{
    return Appearance::get().there;
}

ControlHandle control(WindowPtr window, const Rect& place, const unsigned char* title, short value, short most,
                      short kind, long reference)
{
    Rect rect = place;

    return appearance() ? NewControl(window, &rect, title, true, value, 0, most, kind, reference)
                        : Classic::make(window, place, title, value, most, kind, reference);
}

void forget(WindowPtr window)
{
    if (!appearance())
    {
        Classic::forget(window);
    }
}

void drawOver()
{
    if (!appearance())
    {
        Classic::drawOver();
    }
}

long RegisterAppearanceClient()
{
    return appearance() ? Appearance::get().RegisterAppearanceClient() : Classic::RegisterAppearanceClient();
}

OSErr GetDialogItemAsControl(DialogPtr dialog, short item, ControlHandle* control)
{
    return appearance() ? Appearance::get().GetDialogItemAsControl(dialog, item, control)
                        : Classic::GetDialogItemAsControl(dialog, item, control);
}

long SetThemeWindowBackground(WindowPtr window, short brush, Boolean update)
{
    return appearance() ? Appearance::get().SetThemeWindowBackground(window, brush, update)
                        : Classic::SetThemeWindowBackground(window, brush, update);
}

long DrawThemeListBoxFrame(const Rect* box, unsigned long state)
{
    return appearance() ? Appearance::get().DrawThemeListBoxFrame(box, state)
                        : Classic::DrawThemeListBoxFrame(box, state);
}

long DrawThemeButton(const Rect* box, unsigned short kind, const ButtonLook* look, const ButtonLook* before,
                     UniversalProcPtr erase, UniversalProcPtr label, unsigned long data)
{
    return appearance() ? Appearance::get().DrawThemeButton(box, kind, look, before, erase, label, data)
                        : Classic::DrawThemeButton(box, kind, look, before, erase, label, data);
}

long UseThemeFont(unsigned short font, short script)
{
    return appearance() ? Appearance::get().UseThemeFont(font, script) : Classic::UseThemeFont(font, script);
}

OSErr StandardAlert(short kind, const unsigned char* error, const unsigned char* explanation, const void* options,
                    short* hit)
{
    return appearance() ? Appearance::get().StandardAlert(kind, error, explanation, options, hit)
                        : Classic::StandardAlert(kind, error, explanation, options, hit);
}

OSErr CreateRootControl(WindowPtr window, ControlHandle* root)
{
    return appearance() ? Appearance::get().CreateRootControl(window, root) : Classic::CreateRootControl(window, root);
}

OSErr EmbedControl(ControlHandle control, ControlHandle inside)
{
    return appearance() ? Appearance::get().EmbedControl(control, inside) : Classic::EmbedControl(control, inside);
}

OSErr ActivateControl(ControlHandle control)
{
    return appearance() ? Appearance::get().ActivateControl(control) : Classic::ActivateControl(control);
}

OSErr DeactivateControl(ControlHandle control)
{
    return appearance() ? Appearance::get().DeactivateControl(control) : Classic::DeactivateControl(control);
}

OSErr SetControlVisibility(ControlHandle control, Boolean visible, Boolean draw)
{
    return appearance() ? Appearance::get().SetControlVisibility(control, visible, draw)
                        : Classic::SetControlVisibility(control, visible, draw);
}

OSErr SetControlFontStyle(ControlHandle control, const FontStyle* style)
{
    return appearance() ? Appearance::get().SetControlFontStyle(control, style)
                        : Classic::SetControlFontStyle(control, style);
}

OSErr SetControlData(ControlHandle control, short part, OSType what, long size, const void* data)
{
    return appearance() ? Appearance::get().SetControlData(control, part, what, size, data)
                        : Classic::SetControlData(control, part, what, size, data);
}

ControlHandle FindControlUnderMouse(Point where, WindowPtr window, short* part)
{
    return appearance() ? Appearance::get().FindControlUnderMouse(where, window, part)
                        : Classic::FindControlUnderMouse(where, window, part);
}

short HandleControlClick(ControlHandle control, Point where, short modifiers, ControlActionUPP action)
{
    return appearance() ? Appearance::get().HandleControlClick(control, where, modifiers, action)
                        : Classic::HandleControlClick(control, where, modifiers, action);
}

OSErr IdleControls(WindowPtr window)
{
    return appearance() ? Appearance::get().IdleControls(window) : Classic::IdleControls(window);
}

} // namespace updraft::macos9::platinum
