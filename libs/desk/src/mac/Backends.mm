#include "updraft/desk/Backends.h"

#include "MacDesktop.h"
#include "updraft/desk/Desktop.h"

#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>

using updraft::desk::Desktop;

namespace updraft::desk
{

std::unique_ptr<Desktop> Backends::make(const std::string&)
{
    return std::make_unique<MacDesktop>();
}

// The same calls reach the lock screen and, from the sign-in screen's own session, that one too.
std::unique_ptr<Desktop> Backends::unattended()
{
    NSApplicationLoad(); // no app runs here, and the window server is needed all the same
    return std::make_unique<MacDesktop>(true);
}

} // namespace updraft::desk
