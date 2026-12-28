#include "HostNameLetters.h"

#include <utf8proc.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <memory>

namespace updraft::base
{

std::string HostNameLetters::composed(std::string_view host)
{
    utf8proc_uint8_t* out = nullptr;
    const auto size =
        utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(host.data()), utf8proc_ssize_t(host.size()), &out,
                     utf8proc_option_t(UTF8PROC_STABLE | UTF8PROC_COMPOSE));
    const std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> owned(out, &std::free);

    return size < 0 ? std::string() : std::string(reinterpret_cast<const char*>(out), std::size_t(size));
}

bool HostNameLetters::areFine(std::string_view host)
{
    std::u32string label;

    const auto* at = reinterpret_cast<const utf8proc_uint8_t*>(host.data());
    auto left = utf8proc_ssize_t(host.size());
    while (left > 0)
    {
        utf8proc_int32_t c = 0;
        const auto taken = utf8proc_iterate(at, left, &c);

        if (taken <= 0)
        {
            return false;
        }

        at += taken;
        left -= taken;

        if (c != '.')
        {
            label += char32_t(c);
            continue;
        }

        if (!isLabelFine(label))
        {
            return false;
        }

        label.clear();
    }

    return isLabelFine(label);
}

// An ASCII label may have what it likes ("_dmarc"): it isn't turned into anything.
bool HostNameLetters::isLabelFine(std::u32string_view label)
{
    const auto isAscii = [](char32_t c)
    {
        return c < 0x80;
    };

    return std::all_of(label.begin(), label.end(), isAscii) || std::all_of(label.begin(), label.end(), isFine);
}

// RFC 5892: letters, digits and marks, but for the exceptions of section 2.6, the blocks of 2.4 (marks for symbols and
// notes) and the old Korean letters of 2.9
bool HostNameLetters::isFine(char32_t c)
{
    static constexpr std::u32string_view kMore = U"\u00b7\u0375\u05f3\u05f4\u06fd\u06fe\u0f0b\u3007\u30fb\u200c\u200d";
    static constexpr std::u32string_view kLess = U"\u0640\u07fa\u302e\u302f\u3031\u3032\u3033\u3034\u3035\u303b";

    static constexpr Range kOut[] =
    {
        {
            0x1100,
            0x11ff
        },
        {
            0x20d0,
            0x20ff
        },
        {
            0xa960,
            0xa97c
        },
        {
            0xd7b0,
            0xd7fb
        },
        {
            0x1d100,
            0x1d24f
        }
    };

    if (c < 0x80)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    }

    if (kMore.find(c) != std::u32string_view::npos)
    {
        return true;
    }

    const auto holds = [c](const Range& range)
    {
        return c >= range.first && c <= range.last;
    };

    if (std::any_of(std::begin(kOut), std::end(kOut), holds) || kLess.find(c) != std::u32string_view::npos)
    {
        return false;
    }

    switch (utf8proc_category(utf8proc_int32_t(c)))
    {
    case UTF8PROC_CATEGORY_LL:
    case UTF8PROC_CATEGORY_LO:
    case UTF8PROC_CATEGORY_LM:
    case UTF8PROC_CATEGORY_ND:
    case UTF8PROC_CATEGORY_MN:
    case UTF8PROC_CATEGORY_MC:
        return true;
    default:
        return false;
    }
}

} // namespace updraft::base
