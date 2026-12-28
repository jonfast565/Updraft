#include "updraft/package/GzipDecompressor.h"

#include <cstdlib>
#include <string>
#include <zlib.h>

namespace updraft::pkg
{

using base::Error;

struct GzipDecompressor::Impl
{
    z_stream z{};

    static void* take(void*, unsigned n, unsigned size)
    {
        return std::calloc(n, size);
    } // zlib may be built without its own

    static void give(void*, void* p) { std::free(p); }

    std::string out = std::string(32 * 1024, '\0');
    bool ready = false;

    Impl()
    {
        z.zalloc = &take;
        z.zfree = &give;
        ready = inflateInit2(&z, 16 + MAX_WBITS) == Z_OK; // 16: gzip, and nothing else
    }

    ~Impl() { inflateEnd(&z); }
};

GzipDecompressor::GzipDecompressor()
    : d(std::make_unique<Impl>())
{}

GzipDecompressor::~GzipDecompressor() = default;

std::optional<Error> GzipDecompressor::feed(std::string_view data, const std::function<bool(std::string_view)>& sink)
{
    if (!d->ready)
    {
        return Error(Error::Kind::Io, "not enough memory to unpack");
    }

    d->z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    d->z.avail_in = uInt(data.size());

    for (bool more = true; more;)
    {
        if (m_done)
        {
            return d->z.avail_in > 0
                       ? std::optional<Error>(
                             Error(Error::Kind::Parse, "unexpected data after the end of the compressed stream"))
                       : std::nullopt;
        }

        d->z.next_out = reinterpret_cast<Bytef*>(d->out.data());
        d->z.avail_out = uInt(d->out.size());

        const int currentInflate = inflate(&d->z, Z_NO_FLUSH);

        if (currentInflate != Z_OK && currentInflate != Z_STREAM_END && currentInflate != Z_BUF_ERROR)
        {
            return Error(Error::Kind::Parse, "corrupt compressed data"); // Z_BUF_ERROR: it needs more input
        }

        const std::size_t n = d->out.size() - d->z.avail_out;
        if (n > 0 && !sink(std::string_view(d->out.data(), n)))
        {
            return Error(Error::Kind::TooLarge, "package is larger than the allowed limit");
        }

        m_done = currentInflate == Z_STREAM_END;
        more = d->z.avail_in > 0 || d->z.avail_out == 0 || m_done;

        if (m_done && d->z.avail_in == 0)
        {
            more = false;
        }
    }

    return std::nullopt;
}

} // namespace updraft::pkg
