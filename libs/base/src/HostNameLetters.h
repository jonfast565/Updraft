// +--------------------------------------------------------------------------------------------------+
// | File:        HostNameLetters.h                                                                   |
// | Description: Which characters IDNA 2008 lets into a host name.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <string_view>

namespace updraft::base
{

// Which characters IDNA 2008 lets into a host name. A library that follows UTS #46 lets in more, such as pictures.
class HostNameLetters
{
public:
    static bool areFine(std::string_view host); // UTF-8 in lower case

    // The one way to write it, where Unicode has several ("u" and two dots is "ü"). "" when it isn't UTF-8.
    static std::string composed(std::string_view host);

private:
    struct Range
    {
        char32_t first;
        char32_t last;
    };

    static bool isFine(char32_t c);
    static bool isLabelFine(std::u32string_view label);
};

} // namespace updraft::base
