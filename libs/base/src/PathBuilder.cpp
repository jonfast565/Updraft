#include "updraft/base/PathBuilder.h"

#include "ClassicMacPaths.h"
#include "PosixPaths.h"
#include "RiscOsPaths.h"
#include "WindowsPaths.h"

namespace updraft::base
{

const PathBuilder& PathBuilder::of(PathStyle style)
{
    static const PosixPaths posix;

    static const WindowsPaths windows;
    static const ClassicMacPaths classic;
    static const RiscOsPaths riscos;
    switch (style)
    {
    case PathStyle::Windows:
        return windows;
    case PathStyle::Classic:
        return classic;
    case PathStyle::RiscOs:
        return riscos;
    case PathStyle::Posix:
        break;
    }

    return posix;
}

const PathBuilder* PathBuilder::named(std::string_view name)
{
    for (const PathStyle style : { PathStyle::Posix, PathStyle::Windows, PathStyle::Classic, PathStyle::RiscOs })
    {
        if (of(style).name() == name)
        {
            return &of(style);
        }
    }

    return nullptr;
}

const PathBuilder* PathBuilder::forPlatform(std::string_view platform)
{
    struct Row
    {
        std::string_view family;
        PathStyle style;
    };

    static constexpr Row kFamilies[] =
    {
        {
            "linux",
            PathStyle::Posix
        },
        {
            "macos",
            PathStyle::Posix
        },
        {
            "macosx",
            PathStyle::Posix
        },
        {
            "haiku",
            PathStyle::Posix
        },
        {
            "windows",
            PathStyle::Windows
        },
        {
            "windowsnt",
            PathStyle::Windows
        },
        {
            "windows9x",
            PathStyle::Windows
        },
        {
            "macos9",
            PathStyle::Classic
        },
        {
            "riscos",
            PathStyle::RiscOs
        }
    };

    const std::string_view family = platform.substr(0, platform.find('-'));
    for (const Row& row : kFamilies)
    {
        if (row.family == family)
        {
            return &of(row.style);
        }
    }

    return nullptr;
}

std::string PathBuilder::join(std::string_view folder, std::string_view name) const
{
    std::string out(folder);

    if (out.empty() || out.back() != separator())
    {
        out += separator();
    }

    return out + ownName(name);
}

std::string PathBuilder::build(std::string_view top, const std::vector<std::string>& names) const
{
    std::string out(top);

    for (const std::string& name : names)
    {
        out = join(out, name);
    }

    return out;
}

std::string PathBuilder::nameOf(std::string_view path) const
{
    return std::string(path.substr(path.rfind(separator()) + 1));
}

} // namespace updraft::base
