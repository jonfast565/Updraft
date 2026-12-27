#include "updraft/manage/Limits.h"

#include "updraft/base/Text.h"
#include "updraft/manage/LogLine.h"
#include "updraft/manage/Process.h"
#include "updraft/manage/Service.h"

namespace updraft::manage
{

using base::Text;

std::string Limits::cut(std::string_view s, std::size_t most)
{
    if (s.size() > most)
    {
        s = s.substr(0, most);

        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80)
        {
            s.remove_suffix(1); // no half of a character
        }

        if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0)
        {
            s.remove_suffix(1);
        }
    }

    std::string out = Text::sanitizeUtf8(s);

    for (char& c : out)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
        {
            c = ' ';
        }
    }

    if (out.size() > most)
    {
        return cut(out, most); // what was not valid takes more room once it is
    }

    return out;
}

bool Limits::serviceName(const std::string& name)
{
    return !name.empty() && name.size() <= 200 && name[0] != '-' && cut(name, kName) == name;
}

Service Limits::tidy(Service s)
{
    s.name = cut(s.name, kName);
    s.title = cut(s.title, kTitle);
    return s;
}

Process Limits::tidy(Process p)
{
    p.user = cut(p.user, kName);
    p.name = cut(p.name, kName);
    p.command = cut(p.command, kCommand);
    return p;
}

LogLine Limits::tidy(LogLine l)
{
    l.source = cut(l.source, kName);
    l.text = cut(l.text, kText);
    return l;
}

} // namespace updraft::manage
