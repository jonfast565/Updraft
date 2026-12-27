#include "Members.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

namespace updraft::fleet
{

Members& Members::flag(const char* key, bool* out)
{
    if (const base::Json* v = take(key))
    {
        if (v->isBool())
        {
            *out = v->asBool();
        }
        else
        {
            fail(std::string(key) + " must be true or false");
        }
    }

    return *this;
}

Members& Members::text(const char* key, std::string* out)
{
    if (const base::Json* v = take(key))
    {
        if (v->isString())
        {
            *out = v->asString();
        }
        else
        {
            fail(std::string(key) + " must be text");
        }
    }

    return *this;
}

Members& Members::number(const char* key, int* out)
{
    const base::Json* v = take(key);

    if (!v)
    {
        return *this;
    }

    const double n = v->isNumber() ? v->asNumber() : -1;
    if (n >= 0 && n <= 1e6 && n == double(int(n)))
    {
        *out = int(n);
    }
    else
    {
        fail(std::string(key) + " must be a whole number");
    }

    return *this;
}

void Members::end()
{
    if (!m_j.isObject())
    {
        return;
    }

    for (const auto& [key, v] : m_j.object())
    {
        if (!m_known.contains(key))
        {
            fail("unknown key '" + base::Text::leftUtf16(key, 40) + "'");
        }
    }
}

} // namespace updraft::fleet
