// +--------------------------------------------------------------------------------------------------+
// | File:        Archive.h                                                                           |
// | Description: Unpacks archives with the system's own tools and finds links that lead outside.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Unpacker.h"
// Unpacks archives with the system's own tools.

#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <vector>

namespace updraft::packager
{

class Archive
{
public:
    static bool isOne(const std::string& file); // by its name
    // "" or why not. Nothing outside `folder`, which is empty, is written to.
    static std::string unpack(const std::string& file, const std::string& folder,
                              const std::function<bool()>& cancelled);
    // What archives and file managers leave between the files, which nobody means to install.
    static bool isLitter(const std::string& name);
    // `folder`, or the one folder everything in it is in.
    static std::string contents(std::string folder);
    // A link that leads out of `folder`; "" when none does.
    static std::string strayLink(const std::string& folder);

private:
    static std::vector<std::filesystem::directory_entry> entriesOf(const std::string& folder,
                                                                   std::error_code& ec); // without litter
    static Unpacker unpackerFor(const std::string& file, const std::string& folder);
};

} // namespace updraft::packager
