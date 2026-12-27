#pragma once
#include "Platinum.h"

#include <string>

#include <Quickdraw.h>

namespace updraft::macos9
{

// What the panes draw with, on Macs with and without colors.
class Ink
{
public:
    static constexpr RGBColor kBlack = { 0, 0, 0 }, kWhite = { 0xffff, 0xffff, 0xffff };
    static void use(RGBColor color);
    static RGBColor paper(bool chosen);        // without colors a chosen line is inverted afterwards
    static int width(const std::string& text); // in the font of lists
    // One line in the font of lists, cut at `width` with an ellipsis; how wide it is.
    static int text(const std::string& text, int left, int baseline, int width, bool centred = false);
};

} // namespace updraft::macos9
