#include "updraft/package/Delta.h"

#include "CCtxFree.h"
#include "DCtxFree.h"
#include "PartFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/MappedFile.h"
#include "updraft/base/Sha256.h"
#include "updraft/package/DeltaInfo.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <zstd.h>

namespace updraft::pkg
{

namespace fs = std::filesystem;
using base::Crypto;
using base::Error;
using base::Result;

namespace
{

constexpr char kMagic[5] = { 'U', 'D', 'L', 'T', 1 };
constexpr std::size_t kHeaderSize = 5 + 32 + 32 + 8 + 1;
constexpr int kMaxWindowLog = 30; // 1 GiB reference window: larger packages simply get no delta
constexpr std::size_t kChunk = 1 << 20;

Error ioError(std::string m)
{
    return Error(Error::Kind::Io, std::move(m));
}

std::optional<Error> compressTarget(ZSTD_CCtx* cctx, std::ifstream& target, std::ofstream& out,
                                    const std::string& outPath)
{
    std::string in(kChunk, '\0');
    std::string packed(ZSTD_CStreamOutSize(), '\0');
    ZSTD_inBuffer input{ in.data(), 0, 0 };
    bool last = false;
    for (;;)
    {
        if (!last && input.pos == input.size)
        {
            target.read(in.data(), std::streamsize(in.size()));

            const size_t n = size_t(target.gcount());

            last = n == 0;
            input = { in.data(), n, 0 };
        }

        if (target.bad())
        {
            return ioError("read error on the target package");
        }

        ZSTD_outBuffer output{ packed.data(), packed.size(), 0 };
        const size_t remaining = ZSTD_compressStream2(cctx, &output, &input, last ? ZSTD_e_end : ZSTD_e_continue);

        if (ZSTD_isError(remaining))
        {
            return ioError(std::string("zstd: ") + ZSTD_getErrorName(remaining));
        }

        if (output.pos && !out.write(packed.data(), std::streamsize(output.pos)))
        {
            return ioError("write failed for " + outPath);
        }

        if (last && remaining == 0)
        {
            return std::nullopt;
        }
    }
}

std::optional<Error> decompressInto(ZSTD_DCtx* dctx, std::ifstream& df, PartFile& out, std::int64_t limit,
                                    std::int64_t* written)
{
    std::string in(kChunk, '\0');
    std::string unpacked(ZSTD_DStreamOutSize(), '\0');
    ZSTD_inBuffer input{ in.data(), 0, 0 };
    for (;;)
    {
        if (input.pos == input.size)
        {
            df.read(in.data(), std::streamsize(in.size()));
            input = { in.data(), size_t(df.gcount()), 0 };
        }

        if (df.bad())
        {
            return ioError("read error on the delta");
        }

        if (input.size == 0)
        {
            return Error(Error::Kind::Parse, "truncated delta");
        }

        ZSTD_outBuffer output{ unpacked.data(), unpacked.size(), 0 };
        const size_t result = ZSTD_decompressStream(dctx, &output, &input);

        if (ZSTD_isError(result))
        {
            return Error(Error::Kind::Parse, std::string("corrupt delta: ") + ZSTD_getErrorName(result));
        }

        *written += std::int64_t(output.pos);

        if (*written > limit)
        {
            return Error(Error::Kind::SizeMismatch, "delta expands beyond the declared size");
        }

        if (output.pos && !out.write(std::string_view(unpacked.data(), output.pos)))
        {
            return ioError("write failed for " + out.path());
        }

        if (result == 0)
        {
            return std::nullopt;
        }
    }
}

}

int Delta::windowLogFor(std::int64_t baseSize, std::int64_t targetSize)
{
    int wl = 10;

    while (wl < kMaxWindowLog && (std::int64_t(1) << wl) < std::max(baseSize, targetSize) + 1)
    {
        ++wl;
    }

    return wl;
}

std::string Delta::headerBytes(const std::string& baseSha, const std::string& targetSha, std::int64_t targetSize,
                               int windowLog)
{
    std::string text(kMagic, sizeof kMagic);
    text += baseSha;
    text += targetSha;

    for (int i = 0; i < 8; ++i)
    {
        text += char((std::uint64_t(targetSize) >> (8 * i)) & 0xff);
    }

    text += char(windowLog);
    return text;
}

std::uint64_t Delta::readLe64(const char* p)
{
    std::uint64_t v = 0;

    for (int i = 7; i >= 0; --i)
    {
        v = (v << 8) | static_cast<unsigned char>(p[i]);
    }

    return v;
}

Result<DeltaInfo> Delta::parseHeader(const std::string& h)
{
    if (h.size() < kHeaderSize || std::memcmp(h.data(), kMagic, sizeof kMagic) != 0)
    {
        return Error(Error::Kind::Parse, "not a package delta");
    }

    DeltaInfo info;
    info.baseSha256 = Crypto::toHex(std::string_view(h).substr(5, 32));
    info.targetSha256 = Crypto::toHex(std::string_view(h).substr(37, 32));
    const std::uint64_t size = readLe64(h.data() + 69);
    info.windowLog = static_cast<unsigned char>(h[77]);

    // targetSize bounds the output written before the final hash check (the agent also verified the delta's own hash
    // from the signed manifest before getting here); 9 GiB covers the largest package the reader accepts.
    if (size > (std::uint64_t(9) << 30) || info.windowLog < 10 || info.windowLog > kMaxWindowLog)
    {
        return Error(Error::Kind::Parse, "corrupt delta header");
    }

    info.targetSize = std::int64_t(size);
    return info;
}

std::string Delta::readHeader(std::ifstream& f)
{
    std::string text(kHeaderSize, '\0');

    f.read(text.data(), std::streamsize(text.size()));
    text.resize(size_t(f.gcount()));
    return text;
}

Result<DeltaInfo> Delta::readInfo(const std::string& deltaPath)
{
    std::ifstream f(deltaPath, std::ios::binary);

    if (!f)
    {
        return ioError("cannot read " + deltaPath);
    }

    return parseHeader(readHeader(f));
}

Result<DeltaInfo> Delta::make(const std::string& basePath, const std::string& targetPath, const std::string& outPath,
                              int level)
{
    std::int64_t baseSize = 0;
    std::int64_t targetSize = 0;
    const auto baseSha = base::Sha256::file(basePath, &baseSize);

    if (!baseSha)
    {
        return ioError("cannot read " + basePath);
    }

    const auto targetSha = base::Sha256::file(targetPath, &targetSize);

    if (!targetSha)
    {
        return ioError("cannot read " + targetPath);
    }

    if (baseSize == 0 || targetSize == 0)
    {
        return ioError("empty package");
    }

    const int windowLog = windowLogFor(baseSize, targetSize);

    base::MappedFile baseMap;

    if (!baseMap.open(basePath))
    {
        return ioError("cannot map " + basePath);
    }

    std::ifstream target(targetPath, std::ios::binary);

    if (!target)
    {
        return ioError("cannot read " + targetPath);
    }

    std::unique_ptr<ZSTD_CCtx, CCtxFree> cctx(ZSTD_createCCtx());

    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_windowLog, windowLog);
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_enableLongDistanceMatching, 1);
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_checksumFlag, 1);
    ZSTD_CCtx_setPledgedSrcSize(cctx.get(), std::uint64_t(targetSize));

    if (ZSTD_isError(ZSTD_CCtx_refPrefix(cctx.get(), baseMap.data().data(), baseMap.size())))
    {
        return ioError("zstd: cannot use the base package as reference");
    }

    const std::string header = headerBytes(*baseSha, *targetSha, targetSize, windowLog);
    if (auto err = write(cctx.get(), header, target, outPath))
    {
        return *err;
    }

    return DeltaInfo{ Crypto::toHex(*baseSha), Crypto::toHex(*targetSha), targetSize, windowLog };
}

std::optional<Error> Delta::write(ZSTD_CCtx_s* cctx, const std::string& header, std::ifstream& target,
                                  const std::string& outPath)
{
    // written next to the target and renamed into place only when complete
    const std::string tmp = outPath + ".part";
    std::error_code ec;

    fs::remove(tmp, ec);

    std::optional<Error> err;

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);

        if (!out)
        {
            return ioError("cannot write " + outPath);
        }

        out.write(header.data(), std::streamsize(header.size()));
        err = compressTarget(cctx, target, out, outPath);
        out.close();

        if (!err && !out)
        {
            err = ioError("cannot finalize " + outPath);
        }
    }

    if (!err)
    {
        fs::rename(tmp, outPath, ec);
    }

    if (!err && ec)
    {
        err = ioError("cannot finalize " + outPath + ": " + ec.message());
    }

    if (err)
    {
        fs::remove(tmp, ec);
    }

    return err;
}

Result<DeltaInfo> Delta::apply(const std::string& basePath, const std::string& deltaPath, const std::string& outPath)
{
    std::ifstream df(deltaPath, std::ios::binary);

    if (!df)
    {
        return ioError("cannot read " + deltaPath);
    }

    auto info = parseHeader(readHeader(df));

    if (!info)
    {
        return info.error();
    }

    const auto baseSha = base::Sha256::file(basePath);

    if (!baseSha)
    {
        return ioError("cannot read " + basePath);
    }

    if (Crypto::toHex(*baseSha) != info->baseSha256)
    {
        return Error(Error::Kind::HashMismatch, "the delta was built for a different base package");
    }

    base::MappedFile baseMap;

    if (!baseMap.open(basePath))
    {
        return ioError("cannot map " + basePath);
    }

    std::unique_ptr<ZSTD_DCtx, DCtxFree> dctx(ZSTD_createDCtx());

    ZSTD_DCtx_setParameter(dctx.get(), ZSTD_d_windowLogMax, info->windowLog);

    if (ZSTD_isError(ZSTD_DCtx_refPrefix(dctx.get(), baseMap.data().data(), baseMap.size())))
    {
        return ioError("zstd: cannot use the base package as reference");
    }

    PartFile part(outPath + ".part");

    if (!part.open())
    {
        return ioError("cannot write " + part.path());
    }

    std::int64_t written = 0;

    if (auto err = decompressInto(dctx.get(), df, part, info->targetSize, &written))
    {
        return *err;
    }

    if (!part.close())
    {
        return ioError("write failed for " + part.path());
    }

    if (written != info->targetSize)
    {
        return Error(Error::Kind::SizeMismatch, "delta produced " + std::to_string(written) + " bytes, expected " +
                                                    std::to_string(info->targetSize));
    }

    if (part.digestHex() != info->targetSha256)
    {
        return Error(Error::Kind::HashMismatch, "rebuilt package does not match the delta's target hash");
    }

    if (!part.moveTo(outPath))
    {
        return ioError("cannot move " + outPath + " into place");
    }

    return *info;
}

} // namespace updraft::pkg
