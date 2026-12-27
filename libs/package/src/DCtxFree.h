// +--------------------------------------------------------------------------------------------------+
// | File:        DCtxFree.h                                                                          |
// | Description: Frees a zstd decompression context.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <cstring>
#include <zstd.h>

namespace updraft::pkg
{

struct DCtxFree
{
    void operator()(ZSTD_DCtx* c) const { ZSTD_freeDCtx(c); }
};

} // namespace updraft::pkg
