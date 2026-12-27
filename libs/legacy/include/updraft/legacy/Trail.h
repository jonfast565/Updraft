// +--------------------------------------------------------------------------------------------------+
// | File:        Trail.h                                                                             |
// | Description: Whether a path leads where it seems to, for a client that runs as root on a system  |
// |              with links and with other people's folders.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <functional>
#include <optional>
#include <string>

namespace updraft::legacy
{

// Whether a path leads where it seems to, for a client that runs as root on a system with links and with other people's
// folders. It looks and then acts: whoever swaps a folder in between is not seen (old Mac OS X has no openat()).
class UPDRAFT_LEGACY_EXPORT Trail
{
public:
    struct Seen
    {
        std::string link = {}; // where it leads to, "" = it is no link
        bool root = false;     // root owns it
        bool others = false;   // group or everybody may write
        bool sticky = false;   // but nobody can replace what somebody else owns
    };

    using Look =
        std::function<std::optional<Seen>(const std::string& path)>; // the thing itself; nullopt = nothing there

    enum class End
    {
        Itself,
        Followed
    }; // is the last name used as it is, or what it leads to?
    static bool misled(const std::string& path, const Look& look, End end = End::Itself);

private:
    static bool misled(const std::string& path, const Look& look, End end, int depth);
    static std::optional<std::string> followed(const std::string& part, const Seen& seen, const Look& look);
};

} // namespace updraft::legacy
