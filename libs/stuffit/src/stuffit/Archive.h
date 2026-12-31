// +--------------------------------------------------------------------------------------------------+
// | File:        Archive.h                                                                           |
// | Description: The headers of an archive, one after the other.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackedFile.h"
#include "updraft/stuffit/StuffIt.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy::stuffit
{

// The headers of an archive, one after the other. Both layouts say where a folder starts and where it ends.
class Archive
{
public:
    virtual ~Archive() = default;
    static std::unique_ptr<Archive> open(Stream& from, std::string* why); // from its first byte; null = not one
    // nullopt at the end, and with *why when something is wrong. The packed bytes of a file have to be read before the
    // next call.
    std::optional<PackedFile> next(std::string* why);

protected:
    Archive(Stream& from, std::uint32_t at)
        : m_from(from),
          m_at(at)
    {}

    struct Header
    {
        enum class Kind
        {
            File,
            Folder,
            FolderEnd
        } kind = Kind::File;
        PackedFile file;
        std::string name;
        // only in StuffIt 5
        std::uint32_t at = 0;
        std::uint32_t parent = 0;
    };

    virtual std::string read(Header* header) = 0;     // "" or why not
    bool take(std::size_t count, std::string* bytes); // appends
    bool skipTo(std::uint32_t at);

    static std::uint32_t number(std::string_view s, std::size_t at, int bytes);
    static bool method(unsigned raw, int* method); // false: with a password

    std::uint32_t at() const { return m_at; }

    std::uint32_t folder() const { return m_folders.empty() ? 0 : m_folders.back().at; }

    std::uint32_t m_size = 0; // of the whole archive

private:
    struct Folder
    {
        std::string name;
        std::uint32_t at;
    };

    static bool goodName(std::string_view name);
    Stream& m_from;
    std::uint32_t m_at;
    std::vector<Folder> m_folders;
};

} // namespace updraft::legacy::stuffit
