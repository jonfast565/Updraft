#include "Field.h"

#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <cstdlib>
#include <optional>

namespace updraft::agent
{

std::optional<double> Field::number() const
{
    if (m_v.vt == VT_BSTR)
    {
        return std::strtod(text().c_str(), nullptr);
    }

    if (m_v.vt == VT_I4 || m_v.vt == VT_UI4)
    {
        return double(m_v.ulVal);
    }

    if (m_v.vt == VT_I2 || m_v.vt == VT_UI2)
    {
        return double(m_v.uiVal);
    }

    return std::nullopt;
}

} // namespace updraft::agent
