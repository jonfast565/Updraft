// +--------------------------------------------------------------------------------------------------+
// | File:        IconSheet.h                                                                         |
// | Description: The largest picture in an icon file, which holds several: a Mac's .icns (those that |
// |              are PNGs, as all newer ones have) or a Windows .ico.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/pictures/Picture.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::pictures
{

// The largest picture in an icon file, which holds several: a Mac's .icns (those that are PNGs, as all newer ones have)
// or a Windows .ico. The files come from other people's programs: every size and place in them is checked.
class UPDRAFT_PICTURES_EXPORT IconSheet
{
public:
    static std::optional<Picture> largest(std::string_view bytes, std::string* why);
    // One entry of an .ico, or an icon resource of a Windows program: a PNG, or a bitmap without its file header.
    static std::optional<Picture> windowsEntry(std::string_view bytes);

private:
    static void keepLarger(std::optional<Picture> next, std::optional<Picture>* best);

    static std::optional<Picture> mac(std::string_view bytes);
    static std::optional<Picture> windows(std::string_view bytes);
};

} // namespace updraft::pictures
