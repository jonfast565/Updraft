#include "updraft/base/Idn.h"

#include "updraft/base/Text.h"

#ifdef _WIN32
#include "HostNameLetters.h"
#include "WindowsIcu.h"
#else
#include <idn2.h>

#include <memory>
#endif

#include <algorithm>

namespace updraft::base
{

std::optional<std::string> Idn::toAscii(std::string_view host)
{
    if (host.empty() || host.find('\0') != std::string_view::npos)
    {
        return std::nullopt;
    }

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x80;
    };

    const bool ascii = std::all_of(host.begin(), host.end(), matches);
    if (ascii)
    {
        return Text::lower(host);
    }

    // Strict IDNA 2008, without the UTS #46 mapping that would quietly drop characters such as a zero-width space
    // (a look-alike name); upper case is folded here first, as that mapping would have done.
    const std::string input = Text::lowerUnicode(host); // invalid UTF-8 becomes U+FFFD, which IDNA 2008 refuses

#ifdef _WIN32
    // checked as it came: composing makes ASCII punctuation of a few characters
    return HostNameLetters::areFine(input) ? WindowsIcu::shared().toAscii(HostNameLetters::composed(input))
                                           : std::nullopt;
#else
    char* out = nullptr;

    if (idn2_to_ascii_8z(input.c_str(), &out, IDN2_NFC_INPUT | IDN2_NO_TR46) != IDN2_OK)
    {
        return std::nullopt;
    }

    const std::unique_ptr<char, decltype(&idn2_free)> owned(out, &idn2_free);

    return Text::lower(out);
#endif
}

} // namespace updraft::base
