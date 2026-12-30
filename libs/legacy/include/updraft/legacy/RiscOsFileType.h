// +--------------------------------------------------------------------------------------------------+
// | File:        RiscOsFileType.h                                                                    |
// | Description: RISC OS keeps what a file is beside its bytes, as a number: FEB is an Obey file.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>
#include <string_view>

namespace updraft::legacy
{

// RISC OS keeps what a file is beside its bytes, as a number: FEB is an Obey file. Other systems write it at the end of
// the name, "!Run,feb", and so do packages. A file without it gets the type its ending stands for.
class UPDRAFT_LEGACY_EXPORT RiscOsFileType
{
public:
    static constexpr int kText = 0xfff;
    static constexpr int kData = 0xffd;
    static constexpr int kObey = 0xfeb;
    static constexpr int kProgram = 0xff8;
    static constexpr int kSprites = 0xff9;

    static int written(std::string_view name);         // what a name ends with, -1 = nothing
    static std::string plain(const std::string& name); // without it
    static int of(std::string_view name);              // written there, or else what the name stands for
};

} // namespace updraft::legacy
