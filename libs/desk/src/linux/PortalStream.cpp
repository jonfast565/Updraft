#include "PortalStream.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::desk
{

std::pair<double, double> PortalStream::at(double px, double py, int pixelsWide, int pixelsHigh) const
{
    const double w = width > 0 ? width : pixelsWide;
    const double h = height > 0 ? height : pixelsHigh;

    // the far edge itself is outside the screen
    return { std::clamp(px * w, 0.0, std::max(0.0, w - 1)), std::clamp(py * h, 0.0, std::max(0.0, h - 1)) };
}

bool PortalStream::notifyInPixels(const std::string& currentDesktop)
{
    const auto names = base::Text::split(currentDesktop, ':');

    return std::find(names.begin(), names.end(), "GNOME") != names.end();
}

PortalStream PortalStream::forNotify(const std::string& currentDesktop) const
{
    PortalStream out = *this;

    if (pixelsWide > 0 && pixelsHigh > 0 && notifyInPixels(currentDesktop))
    {
        out.width = pixelsWide;
        out.height = pixelsHigh;
    }

    return out;
}

} // namespace updraft::desk
