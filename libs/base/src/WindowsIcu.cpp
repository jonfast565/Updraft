#include "WindowsIcu.h"

#ifdef _WIN32

namespace updraft::base
{

const WindowsIcu& WindowsIcu::shared()
{
    static const WindowsIcu icu;

    return icu;
}

WindowsIcu::WindowsIcu()
{
    HMODULE library = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (!library)
    {
        library = LoadLibraryExW(L"icuuc.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // Windows 10 before 1903
    }

    if (!library)
    {
        return;
    }

    const auto find = [library](const char* name)
    {
        return reinterpret_cast<void*>(GetProcAddress(library, name));
    };

    const auto open = reinterpret_cast<decltype(&uidna_openUTS46)>(find("uidna_openUTS46"));

    m_toAscii = reinterpret_cast<Convert>(find("uidna_nameToASCII_UTF8"));
    m_toUnicode = reinterpret_cast<Convert>(find("uidna_nameToUnicodeUTF8"));

    if (!open || !m_toAscii || !m_toUnicode)
    {
        return;
    }

    UErrorCode error = U_ZERO_ERROR;

    m_idna = open(UIDNA_CHECK_BIDI | UIDNA_CHECK_CONTEXTJ | UIDNA_CHECK_CONTEXTO | UIDNA_NONTRANSITIONAL_TO_ASCII |
                      UIDNA_NONTRANSITIONAL_TO_UNICODE,
                  &error);
}

std::optional<std::string> WindowsIcu::toAscii(std::string_view host) const
{
    if (!m_idna)
    {
        return std::nullopt;
    }

    // ICU replaces and drops characters. A name it changed is not the one that was meant.
    const auto ascii = converted(m_toAscii, host);

    return ascii && converted(m_toUnicode, *ascii) == host ? ascii : std::nullopt;
}

std::optional<std::string> WindowsIcu::converted(Convert convert, std::string_view name) const
{
    std::string out(1024, '\0'); // a host name has at most 253 characters
    UIDNAInfo info = UIDNA_INFO_INITIALIZER;
    UErrorCode error = U_ZERO_ERROR;
    const int32_t size =
        convert(m_idna, name.data(), int32_t(name.size()), out.data(), int32_t(out.size()), &info, &error);

    if (U_FAILURE(error) || info.errors != 0 || size > int32_t(out.size()))
    {
        return std::nullopt;
    }

    out.resize(std::size_t(size));
    return out;
}

} // namespace updraft::base

#endif
