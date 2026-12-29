// +--------------------------------------------------------------------------------------------------+
// | File:        SetupDisk.h                                                                         |
// | Description: The files of a computer, as an installer changes them.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/Export.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::plain_setup
{

// The files of a computer, as an installer changes them. Paths are the system's own.
class UPDRAFT_PLAIN_SETUP_EXPORT SetupDisk
{
public:
    enum class Kind
    {
        Nothing,
        File,
        Folder,
        Other // a link, a junction, a device
    };

    // A new file that is being written.
    class Output
    {
    public:
        virtual ~Output() = default;
        virtual bool write(std::string_view bytes) = 0;
        virtual bool close() = 0; // false when not all of it arrived
    };

    virtual ~SetupDisk() = default;
    virtual std::string join(const std::string& folder, const std::string& path) const = 0; // "bin/notes" in a folder
    virtual Kind kind(const std::string& path) const = 0;
    virtual bool makeFolder(const std::string& path) = 0;   // one
    virtual bool removeFolder(const std::string& path) = 0; // an empty one
    virtual bool removeFile(const std::string& path) = 0;
    virtual void removeLater(const std::string& path) = 0;                 // when the computer starts again
    virtual bool move(const std::string& from, const std::string& to) = 0; // on one disk, over nothing
    virtual std::vector<std::string> names(const std::string& folder) const = 0;
    virtual std::int64_t freeBytes(const std::string& path) const = 0; // -1 = not known
    virtual std::unique_ptr<Output> create(const std::string& path) = 0;
    virtual std::optional<std::string> read(const std::string& path, std::size_t longest) const = 0;

    bool makeFolders(const std::string& in, const std::string& path, std::vector<std::string>* made); // "a/b" in `in`
    bool removeTree(const std::string& path); // false when some of it stays until the computer starts again
};

} // namespace updraft::plain_setup
