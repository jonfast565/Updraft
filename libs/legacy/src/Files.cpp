#include "updraft/legacy/Files.h"

#include "updraft/base/Crypto.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Progress.h"

#include <functional>
#include <memory>
#include <vector>

namespace updraft::legacy
{

namespace
{

// Hands every block to `use` until the end, an error, or `use` has seen enough (false).
class Blocks
{
public:
    enum class End
    {
        All,
        Stopped,
        Error
    };

    static End each(Stream& in, const std::function<bool(std::string_view)>& use)
    {
        std::vector<char> block(32 * 1024);
        for (;;)
        {
            const std::ptrdiff_t n = in.read(block.data(), block.size());

            if (n < 0)
            {
                return End::Error;
            }

            if (n == 0)
            {
                return End::All;
            }

            if (!use(std::string_view(block.data(), std::size_t(n))))
            {
                return End::Stopped;
            }
        }
    }
};

// Size and SHA-256 as the bytes go by.
class Measure
{
public:
    explicit Measure(std::int64_t expected)
        : m_expected(expected)
    {}

    bool add(std::string_view bytes) // false once there are too many
    {
        m_total += std::int64_t(bytes.size());
        m_hash.add(bytes);
        return m_total <= m_expected;
    }

    bool is(const std::string& sha256)
    {
        return m_total == m_expected && base::Crypto::toHex(m_hash.finish()) == sha256;
    }

private:
    std::int64_t m_expected, m_total = 0;
    base::Sha256 m_hash;
};

} // namespace

bool Files::exists(Host& host, const std::string& path)
{
    return host.open(path, false) != nullptr;
}

std::optional<std::string> Files::read(Host& host, const std::string& path, std::size_t max, std::string* why)
{
    const auto in = host.open(path, false);
    if (in)
    {
        return read(*in, path, max, why);
    }

    *why = "cannot open " + path;
    return std::nullopt;
}

std::optional<std::string> Files::read(Host& host, const Address& file, std::size_t max, std::string* why)
{
    const auto in = open(host, file, why);
    return in ? read(*in, file.text(), max, why) : std::nullopt;
}

std::unique_ptr<Stream> Files::open(Host& host, const Address& file, std::string* why)
{
    if (file.kind() != Address::Kind::Folder)
    {
        return Download::open(host, file, why);
    }

    auto in = host.open(file.path(), false);

    if (!in)
    {
        *why = "cannot open " + file.path();
    }

    return in;
}

std::optional<std::string> Files::read(Stream& in, const std::string& name, std::size_t max, std::string* why)
{
    std::string out;
    const auto end = Blocks::each(in,
                                  [&](std::string_view b)
                                  {
                                      return out.size() + b.size() <= max && (out.append(b), true);
                                  });

    if (end == Blocks::End::All)
    {
        return out;
    }

    *why = end == Blocks::End::Error ? "cannot read " + name : name + " is too large";
    return std::nullopt;
}

namespace
{

bool put(std::unique_ptr<Stream> out, const std::string& path, std::string_view bytes, std::string* why)
{
    const bool wrote = out && out->write(bytes.data(), bytes.size());
    if (out && out->finish() && wrote)
    {
        return true;
    }

    *why = "cannot write " + path;
    return false;
}

} // namespace

bool Files::write(Host& host, const std::string& path, std::string_view bytes, std::string* why)
{
    return put(host.open(path, true), path, bytes, why);
}

bool Files::writePrivate(Host& host, const std::string& path, std::string_view bytes, std::string* why)
{
    return put(host.openPrivate(path), path, bytes, why);
}

bool Files::copyChecked(Host& host, const Address& from, const std::string& to, std::int64_t size,
                        const std::string& sha256, std::string* why)
{
    const auto in = open(host, from, why);

    if (!in)
    {
        return false;
    }

    const auto out = host.open(to, true);

    if (!out)
    {
        *why = "cannot write " + to;
        return false;
    }

    Measure measure(size);
    Progress progress(host, size);
    bool wrote = true;
    const auto end = Blocks::each(*in,
                                  [&](std::string_view b)
                                  {
                                      progress.add(std::int64_t(b.size()));
                                      return measure.add(b) && (wrote = out->write(b.data(), b.size()));
                                  });
    wrote = out->finish() && wrote;

    if (wrote && end == Blocks::End::All && measure.is(sha256))
    {
        return true;
    }

    host.remove(to);
    *why = !wrote                      ? "cannot write " + to + " (is the disk full?)"
           : end == Blocks::End::Error ? "cannot read " + from.text()
                                       : from.text() + " is not the file the publisher approved";
    return false;
}

bool Files::matches(Host& host, const std::string& path, std::int64_t size, const std::string& sha256)
{
    const auto in = Progress::counted(host, host.open(path, false), size);
    Measure measure(size);
    return in &&
           Blocks::each(*in,
                        [&](std::string_view b)
                        {
                            return measure.add(b);
                        }) == Blocks::End::All &&
           measure.is(sha256);
}

} // namespace updraft::legacy
