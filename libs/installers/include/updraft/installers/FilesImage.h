// +--------------------------------------------------------------------------------------------------+
// | File:        FilesImage.h                                                                        |
// | Description: Writes a Mac disk image with a folder of files on it, to be dragged wherever they   |
// |              are wanted.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/Layout.h"

#include <string>

namespace updraft::installers
{

// Writes a Mac disk image with a folder of files on it, to be dragged wherever they are wanted. On a Mac only.
class UPDRAFT_INSTALLERS_EXPORT FilesImage
{
public:
    static std::string write(const Layout& layout, const std::string& file, const Job& job = {}); // "" or why not
};

} // namespace updraft::installers
