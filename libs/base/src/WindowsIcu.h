// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsIcu.h                                                                        |
// | Description: Host names by way of the ICU that comes with Windows 10 and later, so that no       |
// |              library under the LGPL is part of our programs there.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32

#include <windows.h>

#include <optional>
#include <string>
#include <string_view>

#include <icu.h>

namespace updraft::base
{

// Host names by way of the ICU that comes with Windows 10 and later, so that no library under the LGPL is part of our
// programs there. It is loaded when it is needed first: where it is missing, only names that aren't ASCII are refused.
class WindowsIcu
{
public:
    static const WindowsIcu& shared();

    // nullopt when it is not a valid name, or would become another one.
    std::optional<std::string> toAscii(std::string_view host) const;

private:
    using Convert = decltype(&uidna_nameToASCII_UTF8);

    WindowsIcu();

    std::optional<std::string> converted(Convert convert, std::string_view name) const;

    UIDNA* m_idna = nullptr;
    Convert m_toAscii = nullptr;
    Convert m_toUnicode = nullptr;
};

} // namespace updraft::base

#endif
