#include "updraft/base/FormFields.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <cctype>

namespace updraft::base
{

bool FormFields::decode(std::string_view raw, std::string* out)
{
    const auto hex = [&raw](std::size_t at)
    {
        return at < raw.size() && std::isxdigit(static_cast<unsigned char>(raw[at])) != 0;
    };

    std::string spaced(raw);

    for (std::size_t i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == '+')
        {
            spaced[i] = ' ';
        }

        if (raw[i] == '%' && !(hex(i + 1) && hex(i + 2)))
        {
            return false;
        }
    }

    *out = Url::percentDecode(spaced);
    const bool shown = std::none_of(out->begin(), out->end(),
                                    [](unsigned char c)
                                    {
                                        return c < 0x20 || c == 0x7f;
                                    });
    return shown && Text::sanitizeUtf8(*out) == *out;
}

std::optional<FormFields> FormFields::parse(std::string_view raw, std::string* why)
{
    const auto refuse = [why](const char* text)
    {
        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    FormFields f;

    while (!raw.empty())
    {
        const std::size_t end = std::min(raw.find('&'), raw.size());
        const std::string_view item = raw.substr(0, end);
        raw.remove_prefix(std::min(raw.size(), end + 1));

        if (item.empty())
        {
            continue;
        }

        const std::size_t eq = std::min(item.find('='), item.size());
        std::string name, value;

        if (!decode(item.substr(0, eq), &name) || !decode(item.substr(std::min(item.size(), eq + 1)), &value))
        {
            return refuse("a field is not written as a form writes it");
        }

        if (f.m_fields.size() >= kMost)
        {
            return refuse("too many fields");
        }

        if (!f.m_fields.emplace(std::move(name), std::move(value)).second)
        {
            return refuse("a field is there twice");
        }
    }

    return f;
}

std::string FormFields::value(const std::string& name) const
{
    const auto it = m_fields.find(name);
    return it == m_fields.end() ? std::string() : it->second;
}

} // namespace updraft::base
