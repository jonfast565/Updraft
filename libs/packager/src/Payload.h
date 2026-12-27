// +--------------------------------------------------------------------------------------------------+
// | File:        Payload.h                                                                           |
// | Description: Copies what goes into a package together, so that the originals are only read.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The files of a package, copied together so that the originals are only read.

#include "updraft/packager/Finding.h"

#include <functional>
#include <string>

namespace updraft::packager
{

class Payload
{
public:
    // Copies what was found into `folder`, which is empty. "" or why not. `file` becomes the name of the only file, for
    // anything but a folder.
    static std::string gather(const Finding& found, const std::string& folder, std::string* file,
                              const std::function<bool()>& cancelled);

private:
    static std::string gatherFolder(const std::string& from, const std::string& to,
                                    const std::function<bool()>& cancelled);
    static std::string copy(const std::string& from, const std::string& to);
};

} // namespace updraft::packager
