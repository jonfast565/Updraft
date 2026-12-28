// +--------------------------------------------------------------------------------------------------+
// | File:        PopUp.h                                                                             |
// | Description: A button that opens a list to choose from.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Quickdraw.h>
#include <string>
#include <vector>

namespace updraft::macos9
{

// A button that opens a list to choose from. The menu with that number is made by the program, with nothing in it.
class PopUp
{
public:
    static void draw(const Rect& at, const std::string& text, bool can);
    static int choose(short menu, const Rect& at, const std::vector<std::string>& names, int chosen); // -1 = none
};

} // namespace updraft::macos9
