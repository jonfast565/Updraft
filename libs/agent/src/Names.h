// +--------------------------------------------------------------------------------------------------+
// | File:        Names.h                                                                             |
// | Description: Windows: takes the common name or whole subject out of a certificate.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <algorithm>
#include <cstdio>
#endif
#include <string>

namespace updraft::agent
{

#ifdef _WIN32
class Names
{
public:
    static std::string utf8(const std::wstring& w);

    static std::string common(PCCERT_CONTEXT cert);

    static std::string whole(PCCERT_CONTEXT cert);

private:
    template <class Get>
    static std::string text(Get get)
    {
        const DWORD n = get(nullptr, 0); // with the closing zero; 1 = no such name

        if (n <= 1)
        {
            return {};
        }

        std::wstring currentText(n, L'\0');

        get(currentText.data(), n);
        currentText.resize(n - 1);
        return utf8(currentText);
    }
};

#endif

} // namespace updraft::agent
