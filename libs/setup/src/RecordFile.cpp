#include "RecordFile.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace updraft::setup
{

namespace fs = std::filesystem;

bool RecordFile::stream(const std::string& from, const std::string& to, base::Sha256* hash,
                        const std::function<void(double)>& report)
{
    std::ifstream in(base::Fs::path(from), std::ios::binary);

    if (!in)
    {
        return false;
    }

    std::error_code ec;
    const std::uintmax_t size = fs::file_size(base::Fs::path(from), ec);
    const double total = double(std::max<std::uintmax_t>(1, ec ? 1 : size));
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> out(to.empty() ? nullptr : createNew(to), &std::fclose);

    if (!to.empty() && !out)
    {
        return false;
    }

    std::string buf(1 << 20, '\0');
    double done = 0;
    while (in)
    {
        in.read(buf.data(), std::streamsize(buf.size()));

        const std::size_t n = std::size_t(in.gcount());

        if (n == 0)
        {
            break;
        }

        if (out && std::fwrite(buf.data(), 1, n, out.get()) != n)
        {
            return false;
        }

        if (hash)
        {
            hash->add(std::string_view(buf.data(), n));
        }

        done += double(n);

        if (report)
        {
            report(done / total);
        }
    }

    return in.eof() && (!out || std::fclose(out.release()) == 0);
}

} // namespace updraft::setup
