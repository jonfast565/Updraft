// +--------------------------------------------------------------------------------------------------+
// | File:        AppPicture.h                                                                        |
// | Description: The picture of a program, for the software catalogue: what a Mac application (macOS |
// |              only) or a Windows program shows itself with.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"
#include "updraft/pictures/Picture.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::packager
{

// The picture of a program, for the software catalogue: what a Mac application (macOS only) or a Windows program shows
// itself with.
class UPDRAFT_PACKAGER_EXPORT AppPicture
{
public:
    // `path`: an application, a program, or a picture itself (.png, .icns, .ico).
    static std::optional<pictures::Picture> of(const std::string& path, std::string* why = nullptr);
    static std::optional<pictures::Picture> ofProgram(std::string_view file); // the bytes of a Windows program
};

} // namespace updraft::packager
