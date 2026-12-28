#include "Appearance.h"

#include "Platinum.h"
#include "SharedLibrary.h"

namespace updraft::macos9::platinum
{

Appearance::Appearance()
{
#if UPDRAFT_APPEARANCE
    const SharedLibrary library("AppearanceLib");

    there = library.find("RegisterAppearanceClient", RegisterAppearanceClient) &&
            library.find("GetDialogItemAsControl", GetDialogItemAsControl) &&
            library.find("SetThemeWindowBackground", SetThemeWindowBackground) &&
            library.find("DrawThemeListBoxFrame", DrawThemeListBoxFrame) &&
            library.find("DrawThemeButton", DrawThemeButton) && library.find("UseThemeFont", UseThemeFont) &&
            library.find("StandardAlert", StandardAlert) && library.find("CreateRootControl", CreateRootControl) &&
            library.find("EmbedControl", EmbedControl) && library.find("ActivateControl", ActivateControl) &&
            library.find("DeactivateControl", DeactivateControl) &&
            library.find("SetControlVisibility", SetControlVisibility) &&
            library.find("SetControlFontStyle", SetControlFontStyle) &&
            library.find("SetControlData", SetControlData) &&
            library.find("FindControlUnderMouse", FindControlUnderMouse) &&
            library.find("HandleControlClick", HandleControlClick) && library.find("IdleControls", IdleControls);
#endif
}

} // namespace updraft::macos9::platinum
