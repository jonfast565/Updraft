#include "Builder.h"

#include "Item.h"
#include "updraft/base/Error.h"
#include "updraft/base/Fs.h"
#include "updraft/package/TarEntry.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <optional>

namespace updraft::pkg
{

using base::Error;
using base::Fs;

std::optional<base::Error> Builder::blob(const std::string& name, std::string_view data)
{
    TarEntry entry;
    entry.path = name;
    entry.data = std::string(data);

    if (data.empty())
    {
        entry.size = -1;
    }

    return add(entry);
}

std::optional<base::Error> Builder::add(const TarEntry& e)
{
    std::string err;

    if (m_tar.addEntry(e, &err))
    {
        return std::nullopt;
    }

    return ioErr(err.empty() ? "cannot write package" : err);
}

std::optional<Error> Builder::file(const std::string& name, const Item& it)
{
    std::ifstream f(it.abs, std::ios::binary);

    if (!f)
    {
        return Builder::ioErr("cannot read " + base::Fs::utf8(it.abs));
    }

    std::string err;
    if (!m_tar.beginFile(name, it.size, it.mode, &err))
    {
        return Builder::ioErr(err);
    }

    const std::string changed = base::Fs::utf8(it.abs) + " changed while the package was being built";

    for (std::int64_t left = it.size; left > 0;)
    {
        f.read(m_buf.data(), std::streamsize(std::min<std::int64_t>(std::int64_t(m_buf.size()), left)));

        const std::int64_t n = f.gcount();

        if (n <= 0)
        {
            return Builder::ioErr(changed);
        }

        if (!m_tar.writeData(m_buf.data(), n))
        {
            return Builder::ioErr("write failed");
        }

        left -= n;

        if (!went(n))
        {
            return Builder::ioErr("cancelled");
        }
    }

    if (f.peek() != std::char_traits<char>::eof())
    {
        return Builder::ioErr(changed);
    }

    if (!m_tar.endFile())
    {
        return Builder::ioErr("internal error finishing " + name);
    }

    return std::nullopt;
}

} // namespace updraft::pkg
