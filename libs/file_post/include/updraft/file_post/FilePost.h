// +--------------------------------------------------------------------------------------------------+
// | File:        FilePost.h                                                                          |
// | Description: Leaves files for machines on the fleet server's shelf, and takes what machines left |
// |              there for a person.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/file_post/Export.h"
#include "updraft/files/Operation.h"
#include "updraft/files/Progress.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::files
{

class Courier;

}

namespace updraft::file_post
{

// Leaves files for machines on the fleet server's shelf, and takes what machines left there for a person. Everything is
// locked and opened on this computer. When nobody answers it tries again for a while and goes on where it was. Blocks,
// so not for a window's thread.
class UPDRAFT_FILE_POST_EXPORT FilePost
{
public:
    struct Place
    {
        std::string server;
        std::string token;
    };

    struct Host
    {
        std::function<void(const files::Progress&)> progress;
        std::function<bool()> cancelled;
    };

    // What a command has to name for the machines to get them.
    struct Left
    {
        std::string parcel;
        std::string key;
        std::uint64_t size = 0;
        std::vector<std::string> names;
    };

    // What one machine left for a command.
    struct Waiting
    {
        std::string command;
        std::string machine;
        std::string key;
        std::uint64_t size = 0;
    };

    static constexpr const char* kCancelled = "cancelled";

    explicit FilePost(Place place, Host host = {});

    // `paths`: files and folders of this computer. Nothing stays there when it doesn't work.
    base::Result<Left> leave(const std::vector<std::string>& paths) const;
    void drop(const std::string& parcel) const; // no command will name it
    // Into a folder that is there, where nothing is replaced. The reason why not, or "".
    std::string take(const Waiting& parcel, const std::string& folder) const;
    // A new folder in this one for what a machine sends: called like it as far as that can be a name here, with a
    // number when there is one. "" when it can't be made.
    static std::string folderFor(const std::string& machine, const std::string& in);

private:
    class Run;

    Place m_place;
    Host m_host;
};

} // namespace updraft::file_post
