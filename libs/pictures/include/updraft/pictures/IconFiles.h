// +--------------------------------------------------------------------------------------------------+
// | File:        IconFiles.h                                                                         |
// | Description: The two files of a package's icon (model/SoftwareIcon.h), made from any picture.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/pictures/Picture.h"

#include <optional>
#include <string>

namespace updraft::pictures
{

// The two files of a package's icon (model/SoftwareIcon.h), made from any picture.
struct UPDRAFT_PICTURES_EXPORT IconFiles
{
    std::string png;
    std::string plain;

    std::string pngHash() const;
    std::string plainHash() const;
    static IconFiles of(const Picture& picture);
    // From a file: a PNG, .icns or .ico.
    static std::optional<IconFiles> ofFile(const std::string& path, std::string* why);
};

} // namespace updraft::pictures
