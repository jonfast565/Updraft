// +--------------------------------------------------------------------------------------------------+
// | File:        CCtxFree.h                                                                          |
// | Description: Frees a zstd compression context.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <cstring>
#include <zstd.h>

namespace updraft::pkg
{

struct CCtxFree
{
    void operator()(ZSTD_CCtx* c) const { ZSTD_freeCCtx(c); }
};

} // namespace updraft::pkg
