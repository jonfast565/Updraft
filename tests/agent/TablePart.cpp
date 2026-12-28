#include "TablePart.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/model/SystemItem.h"

using namespace updraft;

SystemItem TablePart::service(const std::string& name, bool running)
{
    SystemItem item;
    item.kind = Kind::Service;
    item.name = "x";
    item.service = name;
    item.running = running;

    return item;
}

TablePart::Seen TablePart::look(const SystemItem& i)
{
    if (m_c.blind)
    {
        return { { Is::Unknown, "busy" }, {} };
    }

    const auto it = m_c.has.find(key(i));
    const base::Json now = it == m_c.has.end() ? base::Json() : base::Json(it->second);
    std::int64_t minutes = 0;
    const bool stricter = i.kind == Kind::ScreenLock && base::Text::toInt64(now.asString(), &minutes) && minutes > 0 &&
                          minutes <= i.minutes;

    return { { stricter || now.asString() == value(i) ? Is::InPlace : Is::Differs, "" }, now };
}

TablePart::Done TablePart::to(const std::string& k, const base::Json& v)
{
    if (m_c.beforeChange)
    {
        m_c.beforeChange();
    }

    if (!m_c.trouble.empty())
    {
        return { false, m_c.trouble };
    }

    ++m_c.changes;

    if (m_c.ignores)
    {
        return {};
    }

    if (v.isNull())
    {
        m_c.has.erase(k);
    }
    else
    {
        m_c.has[k] = v.asString();
    }

    return {};
}
