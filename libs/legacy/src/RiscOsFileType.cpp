#include "updraft/legacy/RiscOsFileType.h"

#include "updraft/base/Text.h"

namespace updraft::legacy
{

namespace
{

constexpr std::size_t kSuffix = 4; // ",feb"

constexpr struct
{
    std::string_view name;
    int type;
} kNames[] =
{
    { "!run", RiscOsFileType::kObey },
    { "!boot", RiscOsFileType::kObey },
    { "!help", RiscOsFileType::kText },
    { "!runimage", RiscOsFileType::kProgram },
    { "!sprites", RiscOsFileType::kSprites },
    { "!sprites11", RiscOsFileType::kSprites },
    { "!sprites22", RiscOsFileType::kSprites },
    { "messages", RiscOsFileType::kText }
};

constexpr struct
{
    std::string_view ending;
    int type;
} kEndings[] =
{
    { ".txt", RiscOsFileType::kText },
    { ".md", RiscOsFileType::kText },
    { ".ini", RiscOsFileType::kText },
    { ".jsn", RiscOsFileType::kText },
    { ".json", RiscOsFileType::kText },
    { ".pem", RiscOsFileType::kText },
    { ".log", RiscOsFileType::kText },
    { ".c", RiscOsFileType::kText },
    { ".h", RiscOsFileType::kText },
    { ".css", 0xf79 },
    { ".js", 0xf81 },
    { ".xml", 0xf80 },
    { ".csv", 0xdfe },
    { ".htm", 0xfaf },
    { ".html", 0xfaf },
    { ".pdf", 0xadf },
    { ".png", 0xb60 },
    { ".gif", 0x695 },
    { ".jpg", 0xc85 },
    { ".jpeg", 0xc85 },
    { ".zip", 0xa91 },
    { ".gz", 0xf89 },
    { ".py", 0xa73 },
    { ".lua", 0x18c }
};

} // namespace

int RiscOsFileType::written(std::string_view name)
{
    if (name.size() <= kSuffix || name[name.size() - kSuffix] != ',')
    {
        return -1;
    }

    int type = 0;

    for (const char c : name.substr(name.size() - kSuffix + 1))
    {
        const bool digit = c >= '0' && c <= '9';
        const char low = char(c | 0x20);

        if (!digit && (low < 'a' || low > 'f'))
        {
            return -1;
        }

        type = type * 16 + (digit ? c - '0' : low - 'a' + 10);
    }

    return type;
}

std::string RiscOsFileType::plain(const std::string& name)
{
    return written(name) < 0 ? name : name.substr(0, name.size() - kSuffix);
}

int RiscOsFileType::of(std::string_view name)
{
    if (const int type = written(name); type >= 0)
    {
        return type;
    }

    const std::string low = base::Text::lower(std::string(name));

    for (const auto& known : kNames)
    {
        if (low == known.name)
        {
            return known.type;
        }
    }

    for (const auto& known : kEndings)
    {
        if (low.size() > known.ending.size() && low.ends_with(known.ending))
        {
            return known.type;
        }
    }

    return kData;
}

} // namespace updraft::legacy
