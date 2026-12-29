// +--------------------------------------------------------------------------------------------------+
// | File:        SetupBrand.h                                                                        |
// | Description: Gives the setup program the application's name, version and picture instead of its  |
// |              own.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Layout.h"

#include <string>
#include <string_view>

namespace updraft::installers
{

// Gives the setup program the application's name, version and picture instead of its own. It was built with a fixed
// place for each (apps/updraft9x/plain/setup.rc), so nothing in the file moves.
class SetupBrand
{
public:
    static std::string put(const Layout& layout, std::string* program); // "" or why not

private:
    static std::string bytesOf(std::string_view utf8);

    static bool fill(std::string* program, std::string_view mark, const std::string& text);
    static bool number(std::string* program, const std::string& version);
    static bool picture(std::string* program, const std::string& png, int side);
    static std::string pixels(const std::string& png, int side); // as an icon holds them, with their mask
    static std::string little(std::uint32_t number);
};

} // namespace updraft::installers
