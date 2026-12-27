#include "updraft/package/Sfx.h"

#include "updraft/model/CarriedProof.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>

namespace updraft::pkg
{

namespace fs = std::filesystem;
using base::Error;
using base::Result;

namespace
{

constexpr char kMagic[8] = { 'U', 'D', 'S', 'F', 'X', '0', '0', '1' };
constexpr char kMagic2[8] = { 'U', 'D', 'S', 'F', 'X', '0', '0', '2' };
constexpr std::int64_t kTrailer = 16, kTrailer2 = 24;
constexpr std::int64_t kMaxSig = CarriedProof::kMaxBytes;

Error ioErr(std::string m)
{
    return Error(Error::Kind::Io, std::move(m));
}

std::uint64_t le(const char* p, int bytes)
{
    std::uint64_t v = 0;

    for (int i = bytes - 1; i >= 0; --i)
    {
        v = (v << 8) | static_cast<unsigned char>(p[i]);
    }

    return v;
}

std::string le64(std::uint64_t v)
{
    std::string s(8, '\0');

    for (int i = 0; i < 8; ++i)
    {
        s[size_t(i)] = char((v >> (8 * i)) & 0xff);
    }

    return s;
}

// Exactly `n` bytes at `at`, or nullopt.
std::optional<std::string> readAt(std::ifstream& f, std::int64_t at, std::size_t n)
{
    f.clear();

    if (at < 0 || !f.seekg(at))
    {
        return std::nullopt;
    }

    std::string s(n, '\0');
    f.read(s.data(), std::streamsize(n));

    if (std::size_t(f.gcount()) != n)
    {
        return std::nullopt;
    }

    return s;
}

bool copyBytes(std::ifstream& in, std::int64_t count, std::ofstream& out)
{
    std::string buf(1 << 20, '\0');
    while (count > 0)
    {
        in.read(buf.data(), std::streamsize(std::min<std::int64_t>(std::int64_t(buf.size()), count)));
        const std::streamsize n = in.gcount();

        if (n <= 0 || !out.write(buf.data(), n))
        {
            return false;
        }

        count -= n;
    }

    return true;
}

// Writes `path` through `<path>.part`, renamed into place only when complete.
template <typename Fill>
Result<bool> writeAtomically(const std::string& path, Fill fill)
{
    const std::string tmp = path + ".part";
    std::error_code ec;
    fs::remove(tmp, ec);
    bool ok = false;

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        ok = out && fill(out);
        out.close();
        ok = ok && bool(out);
    }

    if (ok)
    {
        fs::rename(tmp, path, ec);
    }

    if (ok && !ec)
    {
        return true;
    }

    fs::remove(tmp, ec);
    return ioErr("cannot write " + path);
}

// Authenticode appends its certificate table *after* the overlay, so a signed Windows installer no longer ends with
// our trailer. The PE optional header's certificate-table entry says where the signature starts; the trailer then
// ends there (minus up to 7 bytes of alignment padding).
std::int64_t certificateTableOffset(std::ifstream& f, std::int64_t fileSize)
{
    const auto dos = readAt(f, 0, 64);

    if (!dos || (*dos)[0] != 'M' || (*dos)[1] != 'Z')
    {
        return 0;
    }

    const std::int64_t pe = std::int64_t(le(dos->data() + 0x3c, 4));
    std::optional<std::string> h =
        readAt(f, pe, 24 + 240); // "PE\0\0", COFF header, optional header incl. data directories (PE32+)

    if (!h)
    {
        h = readAt(f, pe, 24 + 96 + 5 * 8);
    }

    if (!h || std::memcmp(h->data(), "PE\0\0", 4) != 0)
    {
        return 0;
    }

    const auto magic = le(h->data() + 24, 2);
    const int dirs = magic == 0x20b ? 24 + 112 : (magic == 0x10b ? 24 + 96 : -1);

    if (dirs < 0 || std::int64_t(h->size()) < dirs + 5 * 8)
    {
        return 0;
    }

    const std::int64_t off = std::int64_t(le(h->data() + dirs + 4 * 8, 4));
    const std::int64_t len = std::int64_t(le(h->data() + dirs + 4 * 8 + 4, 4));
    return off && len && off + len <= fileSize ? off : 0;
}

Result<EmbeddedPackage> parseTrailer(std::ifstream& f, std::int64_t end, int maxPad)
{
    const auto corrupt = []
    {
        return Error(Error::Kind::Parse, "corrupt installer trailer");
    };

    // end itself, or (signed files) up to 7 zero bytes of padding before it
    for (int pad = 0; pad < maxPad && end - pad >= kTrailer; ++pad)
    {
        const auto magic = readAt(f, end - pad - 8, 8);

        if (!magic)
        {
            continue;
        }

        if (std::memcmp(magic->data(), kMagic, 8) == 0)
        {
            const std::int64_t at = end - pad - kTrailer;
            const auto t = readAt(f, at, 8);
            // compare unsigned: a size >= 2^63 must not turn negative
            const std::uint64_t size = t ? le(t->data(), 8) : 0;

            if (size == 0 || size > std::uint64_t(at))
            {
                return corrupt();
            }

            return EmbeddedPackage{ at - std::int64_t(size), std::int64_t(size), 0, 0 };
        }

        if (std::memcmp(magic->data(), kMagic2, 8) == 0)
        {
            const std::int64_t at = end - pad - kTrailer2;
            const auto t = at < 0 ? std::nullopt : readAt(f, at, 16);

            if (!t)
            {
                return corrupt();
            }

            const std::uint64_t size = le(t->data(), 8), sig = le(t->data() + 8, 8);

            if (size == 0 || sig == 0 || sig > std::uint64_t(kMaxSig) || sig > std::uint64_t(at) ||
                size > std::uint64_t(at) - sig)
            {
                return corrupt();
            }

            const std::int64_t sigAt = at - std::int64_t(sig);
            return EmbeddedPackage{ sigAt - std::int64_t(size), std::int64_t(size), sigAt, std::int64_t(sig) };
        }
    }

    return Error(Error::Kind::NotFound, "no embedded package");
}

} // namespace

Result<bool> Sfx::write(const std::string& stubPath, const std::string& packagePath, const std::string& outPath,
                        std::string_view signature)
{
    if (std::int64_t(signature.size()) > kMaxSig)
    {
        return Error(Error::Kind::Parse, "the signature is too large");
    }

    std::error_code ec;
    const auto stubSize = std::int64_t(fs::file_size(stubPath, ec));
    std::ifstream stub(stubPath, std::ios::binary);

    if (ec || !stub)
    {
        return ioErr("cannot read stub " + stubPath);
    }

    const auto pkgSize = std::int64_t(fs::file_size(packagePath, ec));
    std::ifstream pkg(packagePath, std::ios::binary);

    if (ec || !pkg)
    {
        return ioErr("cannot read package " + packagePath);
    }

    if (find(stubPath).ok())
    {
        return Error(Error::Kind::Parse, stubPath + " already contains a package");
    }

    auto r = writeAtomically(outPath,
                             [&](std::ofstream& out)
                             {
                                 if (!copyBytes(stub, stubSize, out) || !copyBytes(pkg, pkgSize, out))
                                 {
                                     return false;
                                 }

                                 std::string trailer = signature.empty()
                                                           ? le64(std::uint64_t(pkgSize)) + std::string(kMagic, 8)
                                                           : std::string(signature) + le64(std::uint64_t(pkgSize)) +
                                                                 le64(signature.size()) + std::string(kMagic2, 8);
                                 return bool(out.write(trailer.data(), std::streamsize(trailer.size())));
                             });
    if (!r)
    {
        return r;
    }

    fs::permissions(outPath, fs::status(stubPath, ec).permissions(), ec);
    return true;
}

Result<EmbeddedPackage> Sfx::find(const std::string& exePath)
{
    std::error_code ec;
    const auto fileSize = std::int64_t(fs::file_size(exePath, ec));
    std::ifstream f(exePath, std::ios::binary);

    if (ec || !f)
    {
        return ioErr("cannot read " + exePath);
    }

    std::int64_t end = fileSize;

    if (const std::int64_t cert = certificateTableOffset(f, fileSize); cert > 0)
    {
        end = cert;
    }

    if (end < kTrailer)
    {
        return Error(Error::Kind::NotFound, "no embedded package");
    }

    return parseTrailer(f, end, end == fileSize ? 1 : 8);
}

Result<std::string> Sfx::readSignature(const std::string& exePath)
{
    const auto e = find(exePath);

    if (!e.ok())
    {
        return e.error();
    }

    if (e->sigSize == 0)
    {
        return std::string();
    }

    std::ifstream in(exePath, std::ios::binary);
    const auto s = in ? readAt(in, e->sigOffset, size_t(e->sigSize)) : std::nullopt;

    if (!s)
    {
        return ioErr("cannot read " + exePath);
    }

    return *s;
}

Result<bool> Sfx::copyPackage(const std::string& exePath, const std::string& destPath)
{
    const auto e = find(exePath);

    if (!e.ok())
    {
        return e.error();
    }

    std::ifstream in(exePath, std::ios::binary);

    if (!in || !in.seekg(e->offset))
    {
        return ioErr("cannot read " + exePath);
    }

    return writeAtomically(destPath,
                           [&](std::ofstream& out)
                           {
                               return copyBytes(in, e->size, out);
                           });
}

} // namespace updraft::pkg
