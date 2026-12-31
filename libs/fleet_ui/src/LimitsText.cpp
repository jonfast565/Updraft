#include "updraft/fleet_ui/LimitsText.h"

#include "updraft/base/Text.h"
#include "updraft/console_core/RunText.h"

#include <QStringList>

namespace updraft::fleet_ui
{

QString LimitsText::check(const fleet::ScriptCheck& c)
{
    const auto word = [](const std::string& s)
    {
        return s.find(' ') == std::string::npos ? RunText::q(s) : u'"' + RunText::q(s) + u'"';
    };

    QString line = RunText::q(c.name) + u' ' + RunText::q(fleet::Script::kindName(c.kind)) + u' ' + word(c.value);

    for (const std::string& a : c.args)
    {
        line += u' ' + word(a);
    }

    return line;
}

QString LimitsText::checks(const fleet::Script& s)
{
    QStringList lines;

    for (const fleet::ScriptCheck& c : s.checks)
    {
        lines << check(c);
    }

    return lines.join(u'\n');
}

QString LimitsText::arguments(const fleet::Script& s)
{
    QStringList args;

    for (const std::string& a : s.args)
    {
        args << (a.find(' ') == std::string::npos && !a.empty() ? RunText::q(a) : u'"' + RunText::q(a) + u'"');
    }

    return args.join(u' ');
}

} // namespace updraft::fleet_ui
