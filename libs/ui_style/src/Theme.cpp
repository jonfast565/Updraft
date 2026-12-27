#include "updraft/ui_style/Theme.h"

namespace updraft::ui_style
{

bool isDark(const QPalette& p)
{
    return p.color(QPalette::Window).lightness() < 128;
}

QColor mix(const QColor& a, const QColor& b, qreal t)
{
    return QColor::fromRgbF(
        float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
        float(a.blueF() + (b.blueF() - a.blueF()) * t), float(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

QColor toneColor(Tone t, const QPalette& p)
{
    const bool currentIsDark = isDark(p);
    switch (t)
    {
    case Tone::Accent:
        return currentIsDark ? QColor(0x60, 0xa5, 0xfa) : QColor(0x1d, 0x4e, 0xd8);
    case Tone::Success:
        return currentIsDark ? QColor(0x34, 0xd3, 0x99) : QColor(0x04, 0x78, 0x57);
    case Tone::Warning:
        return currentIsDark ? QColor(0xfb, 0xbf, 0x24) : QColor(0xb4, 0x53, 0x09);
    case Tone::Danger:
        return currentIsDark ? QColor(0xf8, 0x71, 0x71) : QColor(0xb9, 0x1c, 0x1c);
    case Tone::Neutral:
    case Tone::None:
        break;
    }

    return mutedText(p);
}

QColor mutedText(const QPalette& p)
{
    return mix(p.color(QPalette::Window), p.color(QPalette::WindowText), isDark(p) ? 0.62 : 0.58);
}

} // namespace updraft::ui_style
