// +--------------------------------------------------------------------------------------------------+
// | File:        PathStyle.h                                                                         |
// | Description: The ways in which operating systems write a path: /a/b, C:\a\b, Disk:a:b,           |
// |              ADFS::Disc.$.a.b                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::base
{

// The ways in which operating systems write a path: /a/b, C:\a\b, Disk:a:b, ADFS::Disc.$.a.b
enum class PathStyle
{
    Posix,
    Windows,
    Classic,
    RiscOs
};

} // namespace updraft::base
