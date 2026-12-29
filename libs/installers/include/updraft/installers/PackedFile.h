// +--------------------------------------------------------------------------------------------------+
// | File:        PackedFile.h                                                                        |
// | Description: One file, folder or link that an installer puts in place.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::installers
{

// One file, folder or link that an installer puts in place. Its bytes stay on the disk until they are written.
struct UPDRAFT_INSTALLERS_EXPORT PackedFile
{
    enum class Kind
    {
        File,
        Folder,
        Link
    };

    using Sink = std::function<bool(std::string_view)>; // false to stop

    std::string path; // where it goes, with forward slashes
    Kind kind = Kind::File;
    int mode = 0644;
    std::int64_t size = 0; // of a file
    std::string source;    // where a file's bytes are; "" = in `data`
    std::string data;
    std::string target; // of a link

    static PackedFile folder(std::string path, int mode = 0755);
    static PackedFile text(std::string path, std::string data, int mode = 0644);
    static PackedFile onDisk(std::string path, std::string source, std::int64_t size, int mode = 0644);
    static PackedFile link(std::string path, std::string target);

    bool in(Kind k) const { return kind == k; }

    // Hands over a file's bytes. "" or why not, also when they are not as many as `size` says any more.
    std::string read(const Sink& sink) const;

    // Any file's bytes, piece by piece. "" or why not.
    static std::string readFile(const std::string& file, const Sink& sink);

    static std::int64_t total(const std::vector<PackedFile>& files);
    static void sort(std::vector<PackedFile>* files); // by path, so that a folder comes before what is in it
};

} // namespace updraft::installers
