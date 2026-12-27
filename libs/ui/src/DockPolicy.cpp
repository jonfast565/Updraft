#include "updraft/ui/DockPolicy.h"

#include <QGuiApplication>

#ifdef Q_OS_MACOS
#include <ApplicationServices/ApplicationServices.h>
#endif

namespace updraft::ui
{

void DockPolicy::windowVisible(bool visible)
{
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() != QLatin1String("cocoa"))
    {
        return;
    }

    ProcessSerialNumber psn = { 0, kCurrentProcess };
    TransformProcessType(&psn,
                         visible ? kProcessTransformToForegroundApplication : kProcessTransformToUIElementApplication);
#else
    Q_UNUSED(visible)
#endif
}

} // namespace updraft::ui
