// +--------------------------------------------------------------------------------------------------+
// | File:        ClassicArchive.h                                                                    |
// | Description: StuffIt 1.5 to 4: https://github.com/mietek/theunarchiver/wiki/StuffItFormat        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Archive.h"

namespace updraft::legacy::stuffit
{

// StuffIt 1.5 to 4: https://github.com/mietek/theunarchiver/wiki/StuffItFormat
class ClassicArchive : public Archive
{
public:
    static constexpr const char* kDamaged = "The archive is damaged";
    static constexpr const char* kPassword = "The archive has a password";

public:
    static constexpr std::size_t kStart = 22;

    static bool is(std::string_view s);

    ClassicArchive(Stream& from, std::string_view start)
        : Archive(from, std::uint32_t(start.size()))
    {
        m_size = number(start, 6, 4);
    }

protected:
    std::string read(Header* header) override;
};

} // namespace updraft::legacy::stuffit
