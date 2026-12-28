#include "updraft/legacy/Files.h"

#include "Blocks.h"
#include "Measure.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Progress.h"

#include <memory>

namespace updraft::legacy
{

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

    const auto use = [&](std::string_view b)
    {
        return out.size() + b.size() <= max && (out.append(b), true);
    };

    const auto end = Blocks::each(in, use);

    if (end == Blocks::End::All)
    {
        return out;
    }

    *why = end == Blocks::End::Error ? "cannot read " + name : name + " is too large";

    return std::nullopt;
}

bool Files::put(std::unique_ptr<Stream> out, const std::string& path, std::string_view bytes, std::string* why)
{
    const bool wrote = out && out->write(bytes.data(), bytes.size());
    if (out && out->finish() && wrote)
    {
        return true;
    }

    *why = "cannot write " + path;

    return false;
}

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

    const auto use = [&](std::string_view b)
    {
        progress.add(std::int64_t(b.size()));
        return measure.add(b) && (wrote = out->write(b.data(), b.size()));
    };

    const auto end = Blocks::each(*in, use);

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

    const auto use = [&](std::string_view b)
    {
        return measure.add(b);
    };

    return in && Blocks::each(*in, use) == Blocks::End::All && measure.is(sha256);
}

} // namespace updraft::legacy
