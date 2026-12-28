#include "updraft/quick_style/Palette.h"

#include <algorithm>
#include <cmath>

namespace updraft::quick_style
{

Palette::Palette(bool dark, const QColor& main, const QColor& gray)
{
    const auto pick = [dark](QRgb light, QRgb night)
    {
        return QColor(dark ? night : light);
    };

    const QColor m0 = standardMain(dark);
    const QColor g0 = standardGray(dark);
    const QColor color = main.isValid() ? main : m0;
    const QColor otherColor = gray.isValid() ? gray : g0;

    page = tinted(pick(0xffffff, 0x151d2d), g0, otherColor);
    ground = tinted(pick(0xf6f8fb, 0x111826), g0, otherColor);
    raised = tinted(pick(0xffffff, 0x1c263a), g0, otherColor);
    line = tinted(pick(0xd5dce6, 0x2f3c55), g0, otherColor);
    edge = tinted(pick(0x76839a, 0x7384a3), g0, otherColor);
    ink = tinted(pick(0x14233b, 0xe9effa), g0, otherColor);
    quiet = tinted(pick(0xe6ecf4, 0x2b3955), g0, otherColor);
    selected = pale(pick(0xe8effc, 0x20304f), m0, color);
    soft = pale(pick(0xdce8fd, 0x2a4070), m0, color);
    onAccent = tinted(pick(0xffffff, 0x0f1c36), m0, color);

    const QList<QColor> under{ selected, soft, quiet }; // the closest to a word's own lightness decides

    const auto darker = [](const QColor& a, const QColor& b)
    {
        return luminance(a) < luminance(b);
    };

    const QColor worst = dark ? *std::ranges::max_element(under, darker) : *std::ranges::min_element(under, darker);

    muted = readable(otherColor, worst, dark);
    accent = readable(color, worst, dark);
}

double Palette::luminance(const QColor& c)
{
    const auto linear = [](double v)
    {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };

    return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
}

double Palette::contrast(const QColor& a, const QColor& b)
{
    const double x = luminance(a);
    const double y = luminance(b);

    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

// The colour of that hue which is as light as asked; luminance only grows with lightness.
QColor Palette::withLuminance(const QColor& hue, double saturation, double luminance_)
{
    const float h = std::max(0.f, hue.hslHueF()); // a gray has none
    float low = 0;
    float high = 1;

    for (int i = 0; i < 16; ++i)
    {
        const float mid = (low + high) / 2;

        (luminance(QColor::fromHslF(h, float(saturation), mid)) < luminance_ ? low : high) = mid;
    }

    return QColor(QColor::fromHslF(h, float(saturation), high).rgb());
}

QColor Palette::tinted(const QColor& designed, const QColor& standard, const QColor& chosen)
{
    if (chosen == standard)
    {
        return designed;
    }

    const double by = chosen.hslSaturationF() / standard.hslSaturationF();

    return withLuminance(chosen, std::min(1.0, designed.hslSaturationF() * by), luminance(designed));
}

// As pale or as deep as designed: a yellow as bright as a pale blue would glare.
QColor Palette::pale(const QColor& designed, const QColor& standard, const QColor& chosen)
{
    if (chosen == standard)
    {
        return designed;
    }

    const float s = designed.hslSaturationF() * std::min(1.f, chosen.hslSaturationF() / standard.hslSaturationF());

    return QColor(QColor::fromHslF(std::max(0.f, chosen.hslHueF()), s, designed.lightnessF()).rgb());
}

QColor Palette::readable(const QColor& c, const QColor& on, bool dark)
{
    if (contrast(c, on) >= kReadable && (luminance(c) > luminance(on)) == dark)
    {
        return c;
    }

    // a little more: colours are whole numbers
    const double aim = kReadable + 0.1;
    const double at = luminance(on) + 0.05;

    return withLuminance(c, c.hslSaturationF(), dark ? at * aim - 0.05 : at / aim - 0.05);
}

} // namespace updraft::quick_style
