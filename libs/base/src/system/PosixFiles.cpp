#include "PosixFiles.h"
#include "updraft/base/Fs.h"

#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace updraft::base
{

std::filesystem::path PosixFiles::path(const std::string& utf8) const
{
    return std::filesystem::path(utf8);
}

std::string PosixFiles::utf8(const std::filesystem::path& p) const
{
    return p.generic_string();
}

std::optional<std::string> PosixFiles::read(const std::string& path, std::size_t maxBytes, std::string* err) const
{
    std::ifstream in(Fs::path(path), std::ios::binary);

    if (!in)
    {
        Fs::fail(err, "cannot open " + path);
        return std::nullopt;
    }

    std::string data;

    char buf[65536];
    while (in.read(buf, sizeof buf) || in.gcount() > 0)
    {
        data.append(buf, static_cast<std::size_t>(in.gcount()));

        if (data.size() > maxBytes)
        {
            Fs::fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
            return std::nullopt;
        }
    }

    if (in.bad())
    {
        Fs::fail(err, "cannot read " + path);
        return std::nullopt;
    }

    // A folder opens like a file, and is no empty one.
    std::error_code ec;
    if (in.bad() || (data.empty() && std::filesystem::is_directory(Fs::path(path), ec)))
    {
        Fs::fail(err, "cannot read " + path);
        return std::nullopt;
    }

    return data;
}

std::optional<std::string> PosixFiles::readRegular(const std::string& path, std::size_t maxBytes,
                                                   std::string* err) const
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);

    if (fd < 0)
    {
        Fs::fail(err, "cannot open " + path);
        return std::nullopt;
    }

    struct stat st{};
    std::optional<std::string> data;

    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
    {
        data.emplace();
    }
    else
    {
        Fs::fail(err, path + " is not a file");
    }

    char buf[65536];
    for (ssize_t n = 1; data && n != 0;)
    {
        n = ::read(fd, buf, sizeof buf);

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n > 0)
        {
            data->append(buf, std::size_t(n));
        }

        if (n < 0)
        {
            Fs::fail(err, "cannot read " + path);
            data.reset();
        }
        else if (data->size() > maxBytes)
        {
            Fs::fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
            data.reset();
        }
    }

    ::close(fd);
    return data;
}

std::optional<std::string> PosixFiles::readPrefix(const std::string& path, std::size_t n) const
{
    std::ifstream in(Fs::path(path), std::ios::binary);

    if (!in)
    {
        return std::nullopt;
    }

    std::string text(n, '\0');

    in.read(text.data(), static_cast<std::streamsize>(n));

    if (in.bad())
    {
        return std::nullopt;
    }

    text.resize(static_cast<std::size_t>(in.gcount()));
    return text;
}

void PosixFiles::replace(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& ec) const
{
    std::filesystem::rename(from, to, ec);
}

} // namespace updraft::base
