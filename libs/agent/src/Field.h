// +--------------------------------------------------------------------------------------------------+
// | File:        Field.h                                                                             |
// | Description: One value of a row: numbers of 64 bits come as text.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include "updraft/base/Text.h"
#endif

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <cstdlib>
#include <optional>
#endif

namespace updraft::agent
{

#ifdef _WIN32
// One value of a row: numbers of 64 bits come as text.
class Field
{
public:
    Field(IWbemClassObject& row, const wchar_t* name)
    {
        VariantInit(&m_v);

        if (FAILED(row.Get(name, 0, &m_v, nullptr, nullptr)))
        {
            VariantInit(&m_v);
        }
    }

    ~Field() { VariantClear(&m_v); }

    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    std::string text() const
    {
        return m_v.vt == VT_BSTR && m_v.bstrVal
                   ? base::Text::fromUtf16(
                         std::u16string(reinterpret_cast<const char16_t*>(m_v.bstrVal), SysStringLen(m_v.bstrVal)))
                   : std::string();
    }

    std::optional<double> number() const;

private:
    VARIANT m_v;
};

#endif

} // namespace updraft::agent
