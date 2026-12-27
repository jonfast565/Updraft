#include "updraft/desk/Backends.h"

#include "Com.h"
#include "WinDesktop.h"
#include "updraft/desk/Desktop.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>

namespace updraft::desk
{

std::unique_ptr<Desktop> Backends::make(const std::string&)
{
    return std::make_unique<WinDesktop>();
}

std::unique_ptr<Desktop> Backends::unattended()
{
    SetProcessDpiAwarenessContext(
        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // the app's window system does this for it: true pixels
    return std::make_unique<WinDesktop>(true);
}

} // namespace updraft::desk
