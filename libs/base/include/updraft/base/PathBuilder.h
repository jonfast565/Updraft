// +--------------------------------------------------------------------------------------------------+
// | File:        PathBuilder.h                                                                       |
// | Description: Builds the text of a path as one operating system writes it, and takes it apart.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/PathStyle.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

// Builds the text of a path as one operating system writes it, and takes it apart. It only works on text: nothing here
// looks at a disk, so every system's paths can be made and tested on every other one. Names are given and returned as
// most systems write them ("notes.txt"), also where the system itself writes them in another way ("notes/txt").
class UPDRAFT_BASE_EXPORT PathBuilder
{
public:
    static const PathBuilder& of(PathStyle style);
    static const PathBuilder* named(std::string_view name);           // by its name(); nullptr for an unknown one
    static const PathBuilder* forPlatform(std::string_view platform); // "linux-x64"; nullptr for an unknown one

    virtual ~PathBuilder() = default;

    virtual PathStyle style() const = 0;
    virtual std::string_view name() const = 0; // "posix", "windows", "classic", "riscos"
    virtual char separator() const = 0;

    std::string join(std::string_view folder, std::string_view name) const;
    std::string build(std::string_view top, const std::vector<std::string>& names) const;

    // "C:\\" for "C:\\a.log"; "" when nothing is above it.
    virtual std::string folderOf(std::string_view path) const = 0;
    virtual std::string nameOf(std::string_view path) const;

    // Names a place whatever folder is the current one, and has no way up in it. The last part may have * and ?.
    virtual bool absolute(std::string_view path) const = 0;
    virtual std::string problemOf(std::string_view name) const = 0; // "" or why no file can have this name

    // Between the one way of writing paths that scripts use ("/Disk/a.txt", "C:/a.txt") and the system's own; UTF-8.
    virtual std::string fromScript(std::string_view path) const = 0;
    virtual std::string toScript(std::string_view path) const = 0;

    // How a path begins. root() is what every full path begins with, isTop() says whether a text is a drive or a disc,
    // and topNeeded() has an example where a full path needs one.
    virtual std::string_view root() const { return {}; }

    virtual bool isTop(std::string_view) const { return false; }

    virtual std::string_view topNeeded() const { return {}; }

    virtual bool hasServers() const { return false; } // \\server\share

protected:
    virtual std::string ownName(std::string_view name) const { return std::string(name); } // a name as it is in a path
};

} // namespace updraft::base
