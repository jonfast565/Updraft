#include "Ink.h"

#include "MacFile.h"
#include "MacSystem.h"

#include <algorithm>

#include <TextUtils.h>

namespace updraft::macos9
{

void Ink::use(RGBColor color)
{
    MacSystem::color() ? RGBForeColor(&color) : ForeColor(color.red ? whiteColor : blackColor);
}

RGBColor Ink::paper(bool chosen)
{
    return MacSystem::color() && chosen ? LMGetHiliteRGB() : kWhite;
}

int Ink::width(const std::string& text)
{
    Str255 otherText;

    MacFile::pstring(text, otherText);
    platinum::UseThemeFont(platinum::kViewsFont, platinum::kSystemScript);
    return StringWidth(otherText);
}

int Ink::text(const std::string& text, int left, int baseline, int width, bool centred)
{
    Str255 otherText;

    MacFile::pstring(text, otherText);
    platinum::UseThemeFont(platinum::kViewsFont, platinum::kSystemScript);
    TextMode(srcOr);
    use(kBlack);
    TruncString(short(width), otherText, TruncCode(0)); // at the end

    const int wide = std::min<int>(StringWidth(otherText), width);

    MoveTo(short(centred ? left + (width - wide) / 2 : left), short(baseline));
    DrawString(otherText);
    return wide;
}

} // namespace updraft::macos9
