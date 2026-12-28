#include "updraft/ui/WindowPlatform.h"

#include <qtenvironmentvariables.h>

namespace updraft::ui
{

namespace
{

constexpr char kPlatform[] = "QT_QPA_PLATFORM";
bool ours = false;

}

QByteArray WindowPlatform::of(const QByteArray& wayland, const QByteArray& x11, const QByteArray& own)
{
    return own.isEmpty() && !wayland.isEmpty() && !x11.isEmpty() ? QByteArrayLiteral("xcb;wayland") : QByteArray();
}

void WindowPlatform::choose()
{
    const QByteArray platform = of(qgetenv("WAYLAND_DISPLAY"), qgetenv("DISPLAY"), qgetenv(kPlatform));

    ours = !platform.isEmpty();

    if (ours)
    {
        qputenv(kPlatform, platform);
    }
}

void WindowPlatform::chosen()
{
    if (ours)
    {
        qunsetenv(kPlatform);
    }
}

} // namespace updraft::ui
