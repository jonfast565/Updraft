// +--------------------------------------------------------------------------------------------------+
// | File:        Tree.h                                                                              |
// | Description: A folder of files that was unpacked or copied here, and the applications in it.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Payload.h"

#include <string>
#include <vector>

namespace updraft::macosx
{

// A folder of files that was unpacked or copied here, and the applications in it.
class Tree
{
public:
    static bool exists(const std::string& path); // the thing itself, also a link that leads nowhere
    static bool remove(const std::string& path); // all of it, never across to another disk; true when it is gone
    static bool sameDisk(const std::string& a, const std::string& b);
    // Nobody but the owner may change it, nothing in it runs as somebody else, and it is root's when root installs it.
    static bool tidy(const std::string& path);
    static std::vector<legacy::Payload::Item> list(const std::string& folder);
    // Whether what is at `there` is an earlier version of `now`: the same bundle identifier, creator or application in
    // it.
    static bool sameApplication(const std::string& there, const std::string& now);

private:
    static legacy::Payload::Kind kindOf(const std::string& path, bool lookInside);
    static std::vector<std::string> names(const std::string& folder);
    static std::string identity(const std::string& path);
};

} // namespace updraft::macosx
