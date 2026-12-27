#include "updraft/package/ZstdDecompressor.h"

#include <zstd.h>

namespace updraft::pkg
{

using base::Error;

struct ZstdDecompressor::Impl
{
    ZSTD_DCtx* ctx = ZSTD_createDCtx();
    std::string out = std::string(ZSTD_DStreamOutSize(), '\0');

    ~Impl() { ZSTD_freeDCtx(ctx); }
};

ZstdDecompressor::ZstdDecompressor()
    : d(std::make_unique<Impl>())
{}

ZstdDecompressor::~ZstdDecompressor() = default;

std::optional<Error> ZstdDecompressor::feed(std::string_view data, const std::function<bool(std::string_view)>& sink)
{
    ZSTD_inBuffer in{ data.data(), data.size(), 0 };
    while (in.pos < in.size)
    {
        if (m_frameDone)
        {
            return Error(Error::Kind::Parse, "unexpected data after the end of the compressed stream");
        }

        ZSTD_outBuffer ob{ d->out.data(), d->out.size(), 0 };
        const size_t result = ZSTD_decompressStream(d->ctx, &ob, &in);

        if (ZSTD_isError(result))
        {
            return Error(Error::Kind::Parse, std::string("corrupt compressed data: ") + ZSTD_getErrorName(result));
        }

        if (ob.pos > 0 && !sink(std::string_view(d->out.data(), ob.pos)))
        {
            return Error(Error::Kind::TooLarge, "package is larger than the allowed limit");
        }

        m_midFrame = result != 0;

        if (result == 0)
        {
            m_frameDone = true;
        }
    }

    return std::nullopt;
}

} // namespace updraft::pkg
