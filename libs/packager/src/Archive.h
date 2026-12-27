#pragma once
// Unpacks archives with the system's own tools.

#include <functional>
#include <string>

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
};

} // namespace updraft::packager
