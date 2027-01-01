#include "updraft/legacy/DiskNames.h"

#include "updraft/base/Text.h"
#include "updraft/files/Names.h"

#include <algorithm>
#include <vector>

namespace updraft::legacy
{

using base::PathBuilder;
using base::PathStyle;
using base::Text;

// Files on Unix have UTF-8 names whatever its windows draw.
std::string DiskNames::encoded(std::string_view text) const
{
    if (m_style == PathStyle::Posix)
    {
        return std::string(text);
    }

    std::string out = Charset::fromUtf8(text, m_charset);

    return Charset::toUtf8(out, m_charset) == text ? out : std::string();
}

std::string DiskNames::decoded(std::string_view native) const
{
    return m_style == PathStyle::Posix ? std::string(native) : Charset::toUtf8(native, m_charset);
}

// The two that are another system's separator change places, as every Mac since 2001 shows them.
std::string DiskNames::nativeName(std::string_view name) const
{
    std::string text(name);

    if (m_style == PathStyle::Classic)
    {
        std::ranges::replace(text, ':', '/');
    }

    if (m_style == PathStyle::RiscOs)
    {
        text = PathBuilder::of(m_style).fromScript(text);
    }

    return encoded(text);
}

std::string DiskNames::native(std::string_view path) const
{
    if (m_style == PathStyle::Posix || m_style == PathStyle::Windows)
    {
        return encoded(PathBuilder::of(m_style).fromScript(path));
    }

    const std::vector<std::string> parts = Text::split(path.substr(path.starts_with('/') ? 1 : 0), '/');
    std::string out = encoded(parts.front()); // the disk: no name in a folder

    if (out.empty())
    {
        return {};
    }

    if (m_style == PathStyle::Classic)
    {
        std::ranges::replace(out, ':', '/');
    }

    for (std::size_t i = 1; i < parts.size(); ++i)
    {
        const std::string name = nativeName(parts[i]);

        if (name.empty())
        {
            return {};
        }

        out += PathBuilder::of(m_style).separator() + name;
    }

    return out;
}

std::string DiskNames::name(std::string_view native) const
{
    std::string text = decoded(native);

    if (m_style == PathStyle::Classic)
    {
        std::ranges::replace(text, '/', ':');
    }

    return m_style == PathStyle::RiscOs ? PathBuilder::of(m_style).toScript(text).substr(1) : text;
}

std::string DiskNames::top(std::string_view native) const
{
    switch (m_style)
    {
    case PathStyle::Classic:
        return "/" + name(native.ends_with(':') ? native.substr(0, native.size() - 1) : native);
    case PathStyle::RiscOs:
        return "/" + decoded(native);
    case PathStyle::Windows:
        return PathBuilder::of(m_style).toScript(decoded(native));
    case PathStyle::Posix:
        break;
    }

    return std::string(native);
}

std::string DiskNames::path(std::string_view native) const
{
    if (m_style != PathStyle::Classic)
    {
        const std::string text = decoded(native);

        return text.empty() ? std::string() : PathBuilder::of(m_style).toScript(text);
    }

    std::string out;

    for (const std::string& part : Text::split(native, ':'))
    {
        out += part.empty() ? std::string() : "/" + name(part);
    }

    return out;
}

bool DiskNames::survives(std::string_view native) const
{
    const std::string text = name(native);

    // A "?" on Windows stands for a letter that this client can't be told.
    const bool lost = m_style == PathStyle::Windows && native.find('?') != std::string_view::npos;

    return !lost && files::Names::part(text) && nativeName(text) == native;
}

bool DiskNames::isShort(std::string_view name)
{
    const std::size_t dot = name.find('.');
    const std::string_view ending = dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1);

    const auto odd = [](char c)
    {
        return std::string_view(" .+,;=[]").find(c) != std::string_view::npos;
    };

    return !name.substr(0, dot).empty() && name.substr(0, dot).size() <= 8 && ending.size() <= 3 &&
           std::ranges::none_of(name.substr(0, dot), odd) && std::ranges::none_of(ending, odd);
}

bool DiskNames::possible(std::string_view name, bool shortOnly) const
{
    const std::string own = nativeName(name);
    const bool spelled = m_style == PathStyle::RiscOs; // it judges them as they are written elsewhere

    return !own.empty() && PathBuilder::of(m_style).problemOf(spelled ? name : std::string_view(own)).empty() &&
           (!shortOnly || isShort(name));
}

} // namespace updraft::legacy
