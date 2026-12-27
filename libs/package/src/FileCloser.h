// +--------------------------------------------------------------------------------------------------+
// | File:        FileCloser.h                                                                        |
// | Description: Closes a C file when its owner goes.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>

namespace updraft::pkg
{

struct FileCloser
{
    void operator()(std::FILE* f) const { std::fclose(f); }
};

} // namespace updraft::pkg
