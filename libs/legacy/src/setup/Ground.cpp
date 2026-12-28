#include "Ground.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;
using Style = Paths::Style;

bool Ground::absolute(std::string_view p)
{
    return !p.empty() && (p[0] == '/' || p[0] == '\\' || (p.size() > 1 && p[1] == ':'));
}

std::string Ground::clean(std::string_view in)
{
    const std::string replaced = Text::replaceAll(in, "\\", "/");
    std::string root = replaced.rfind("//", 0) == 0 ? "//" : replaced.rfind('/', 0) == 0 ? "/" : "";

    if (replaced.size() > 1 && replaced[1] == ':')
    {
        root = replaced.substr(0, 2) + "/";
    }

    std::vector<std::string> parts;

    for (const std::string& s :
         Text::split(std::string_view(replaced).substr(std::min(root.size(), replaced.size())), '/'))
    {
        if (s == ".." && !parts.empty())
        {
            parts.pop_back();
        }
        else if (!s.empty() && s != "." && s != "..")
        {
            parts.push_back(s);
        }
    }

    return root + Text::join(parts, "/");
}

std::string Ground::folderOf(const std::string& path)
{
    const std::size_t cut = path.rfind('/');

    if (cut == std::string::npos || cut + 1 == path.size())
    {
        return {};
    }

    if (cut == 0)
    {
        return "/";
    }

    return path[cut - 1] == ':' ? path.substr(0, cut + 1) : path.substr(0, cut);
}

bool Ground::inside(const std::string& path, const std::string& folder)
{
    const std::string lower = Text::lower(path);
    const std::string text = Text::lower(folder);

    return !text.empty() && (lower == text || lower.rfind(text.back() == '/' ? text : text + "/", 0) == 0);
}

std::string Ground::written(const std::string& path) const
{
    const Style style = host.paths().style();

    if (style == Style::Posix)
    {
        return path;
    }

    if (style == Style::Windows)
    {
        return Text::replaceAll(path, "/", "\\");
    }

    return Text::replaceAll(path.rfind('/', 0) == 0 ? path.substr(1) : path, "/", ":");
}

std::string Ground::native(const std::string& path) const
{
    return host.paths().style() == Style::Posix ? path : Charset::fromUtf8(written(path), host.charset());
}

std::string Ground::script(const std::string& native) const
{
    const Style style = host.paths().style();

    if (style == Style::Posix)
    {
        return clean(native);
    }

    const std::string text = Charset::toUtf8(native, host.charset());

    return clean(style == Style::Windows ? text : "/" + Text::replaceAll(text, ":", "/"));
}

std::string Ground::impossible(const std::string& name) const
{
    const Style style = host.paths().style();

    if (style == Style::Posix)
    {
        return name.size() > 255 ? "is too long for this system" : "";
    }

    const std::string own = Charset::fromUtf8(name, host.charset());

    if (Charset::toUtf8(own, host.charset()) != name)
    {
        return "has a character this system does not have";
    }

    constexpr std::size_t kLongestOnMacOS9 = 31;
    if (style == Style::Classic)
    {
        return own.size() > kLongestOnMacOS9 ? "is longer than the 31 characters Mac OS 9 allows" : "";
    }

    if (own.find_first_of("<>:\"|?*") != std::string::npos || own.back() == '.' || own.back() == ' ')
    {
        return "cannot be a file's name on Windows";
    }

    const auto odd = [](char c)
    {
        return static_cast<unsigned char>(c) >= 0x80;
    };

    std::string plain = own;

    std::replace_if(plain.begin(), plain.end(), odd, 'x');
    return Paths::validName(plain) ? "" : "cannot be a file's name on Windows";
}

std::optional<std::vector<std::string>> Ground::list(const std::string& folder) const
{
    auto names = computer.list(native(folder));

    if (!names || host.paths().style() == Style::Posix)
    {
        return names;
    }

    for (std::string& n : *names)
    {
        n = Charset::toUtf8(n, host.charset());
    }

    return names;
}

bool Ground::copy(const std::string& from, const std::string& to, bool fromPackage, std::string* sha256)
{
    if (!safe(from, true) || !safe(to, true))
    {
        return false;
    }

    if (const auto done = computer.copy(native(from), native(to), fromPackage))
    {
        return *done;
    }

    const auto in = host.open(native(from), false);
    const auto out = in ? host.open(native(to), true) : nullptr;

    if (!out)
    {
        return false;
    }

    std::vector<char> block(32 * 1024);
    std::ptrdiff_t n = 0;
    bool wrote = true;
    base::Sha256 hash;

    while (wrote && (n = in->read(block.data(), block.size())) > 0)
    {
        if (sha256)
        {
            hash.add(std::string_view(block.data(), std::size_t(n)));
        }

        wrote = out->write(block.data(), std::size_t(n));

        if (copied)
        {
            copied(n);
        }
    }

    if (out->finish() && wrote && n == 0)
    {
        if (sha256)
        {
            *sha256 = base::Crypto::toHex(hash.finish());
        }

        return true;
    }

    remove(to);
    return false;
}

std::string Ground::sha256(const std::string& path) const
{
    const auto in = host.open(native(path), false);
    std::vector<char> block(32 * 1024);
    std::ptrdiff_t n = in ? 0 : -1;
    base::Sha256 hash;

    while (in && (n = in->read(block.data(), block.size())) > 0)
    {
        hash.add(std::string_view(block.data(), std::size_t(n)));
    }

    return n == 0 ? base::Crypto::toHex(hash.finish()) : std::string();
}

bool Ground::move(const std::string& from, const std::string& to)
{
    if (rename(from, to))
    {
        return true;
    }

    if (kind(from) == Kind::Link)
    {
        return makeLink(computer.linkTarget(native(from)), to) && remove(from);
    }

    const std::string half = to + ".t";
    const int mode = computer.mode(native(from));

    remove(half);

    if (!copy(from, half) || (mode >= 0 && !setMode(half, mode)) || !rename(half, to))
    {
        remove(half);
        return false;
    }

    return remove(from);
}

std::optional<std::string> Ground::read(const std::string& path, std::string* why) const
{
    return Files::read(host, native(path), kMaxText, why);
}

bool Ground::write(const std::string& path, std::string_view bytes, std::string* why)
{
    if (safe(path, true) && Files::write(host, native(path), bytes, why))
    {
        return true;
    }

    *why = "cannot write " + path;

    return false;
}

} // namespace updraft::legacy
